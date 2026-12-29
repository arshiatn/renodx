// Path-Traced Torch Light's RTXDI passes (PT DI step 4c, gate W4) on the GPU: the helper's own rt_di_initial,
// rt_di_temporal, rt_di_spatial and rt_di_shade (dlaa_helper, compiled with the defines build.ps1's list gives them,
// PATH_REGIR, RTXDI's -I) over a 3840 x 2160 floor of DI pixels, 8 x 8 tiles each listing its own set of the 40 lights (1 to
// 32 of them, in the lights' order, as rt_lights' LIGHTS_DI build writes the mask's tile words and the members).
// 1. Initial sampling: every pick is a listed light; with every light at one place (the same target for each) the picks
//    are uniform over the tile's list (chi-square over 16 frames, |z| <= 4) and each reservoir's weight W is the list's
//    size (RIS with uniform candidates: W = sum of target x n / M over target = n).
// 2. Spatial reuse (a neighbour within 32 px, eight at a short history): no pixel's output reservoir holds a light its
//    tile does not list (an unlisted light keeps the game's unshadowed light: RTXDI's target is 0 for it). CONTROL: the
//    members off (every light a member, the lists as before) must put unlisted lights in the output.
// 3. The shading: every pixel's two DI lights finite and >= 0, the slm one > 0 at every pixel (all lights visible), the
//    skinlm one 0 (no skin pixel).
// 0. rt_di_temporal's DXIL traces the temporal bias ray (a TraceRayInline in this trace's scene, t0, and one in the last
//    trace's, t15: the pixel's ray origin is rt_di_initial's, di_origin, so no StartPast of its own; none when
//    RTXDI_ALLOWED_BIAS_CORRECTION is left undefined and the pass compiles 1/M alone); no other
//    pass asks t15, but the shading for its two smoke rays.
// 4. The temporal pass (DI_HISTORY, spatial off) over a last trace whose surface no light reaches (10 km beside the
//    picture, so a still one, not a body that moved: SurfaceGone; the light places the same; its reservoirs empty with
//    M 20, as after a disocclusion's fallback, which count as RTX Remix's 4): ray traced and basic bias correction keep
//    the one-frame light (within 1 %); CONTROL: OFF (1/M) divides it by 5 (within 1 % of the light; a history of 20 by
//    21).
// 5. Light colours with a negative channel (the addon sends the game's unclamped: fa1_ B2, fa9_ U3): every pixel's slm
//    light finite and > 0, its green 0 (DiLight takes the colour at 0 and up, as LightArriving). CONTROL: a build before
//    the fix (DiStore zeroed a pixel with any negative channel) fails every pixel.
// 6. Light translation (review pdi4cr_ S9): a permuted light_previous with one light new and one of the last trace's
//    gone; the history's picks (marked by their uv) follow their light to its new index (RAB_TranslateLightIndex, the
//    list's map back, light_maps) and the gone light's history is killed. CONTROL: light_previous each its own place
//    (the lights not moved) must carry none to the new index and pick the gone light's history.
// 7. A light at a pixel's point (d = 0, review pdi4cr_ S10): DiLight is 0 there, so no NaN reaches the target or the
//    reservoirs, with or without the target guard; that pixel never picks it, every pixel's slm light finite and > 0. It
//    does not reach DiVisible's LIGHT_RAY_FLOOR (the pixel's ray origin is SurfaceOffset above its point).
// 8. A light at a pixel's ray origin (d = 0 for DiVisible, review pdr_ S1), its tile listing that light alone: the pixel
//    picks it and its slm light is > 0 (DiVisible reads a light within LIGHT_RAY_FLOOR visible, as rt_lights keeps its
//    bit). CONTROL: 6c81d89c5's rt_di_surface.hlsli (read it shadowed) gives 0 there and fails.
// Parts 9-25 (R-2379; 24, 25: the torches' history, R-2520), each with mutants: builds of the shaders with one text changed, which must fail the part's check.
// 9. Stratified picks (I2): eight listed lights, one of them lit: each candidate has its own light, so W is 1 at every
//    pixel. Mutant: independent picks.
// 10. Always eight candidates (I3): five listed lights, one lit: its W is 5 / 8 or 10 / 8 (the second in 0.6 of the
//    pixels, mean 1). Mutant: as many candidates as lights.
// 11. Empty reservoirs (I9): the initial, temporal and spatial passes each over reservoirs full of an old pick, the
//    screen's left half no DI pixels: their reservoirs come out empty. Mutants: a pass that leaves them.
// 12. A cell's light weights (B2): 0 only where the light reaches no surface that reads the cell (within 4.3 radii); the
//    falloff at the volume's average distance (a Monte Carlo mean) where all of it is well in reach; what the light gives
//    any part of the volume at most 4 (linear: 2) times the weight. Mutants: the volume's nearest point; no weight where the
//    volume's centre, or all of it, is out of reach.
// 13. The lights' spheres (B3): under Ray Reconstruction the points lie on the sphere's near side, even over its solid
//    angle, the pdf one over it; the centre from inside it, or without Ray Reconstruction. Mutants: a disk's points; points
//    not even.
// 14. Similar materials (B9): RTXPT's three tests and the light model, over random light surfaces, against the CPU's.
//    Mutants: each test left out.
// 15. The temporal bias ray (B6) starts at the history's surface: the floor between either surface and the light. Mutant:
//    CONTROL_DI_BIAS_RAY_CURRENT.
// 16. The spatial reuse's settings (B15-B17): the library's two stratified neighbours, RTXPT's target history, no discount of
//    naive samples (part 4); the test arm DI_OFFSETS_LOW_DISCREPANCY RTXPT's one neighbour on the plain table. build.ps1's
//    mode and the table rt_d3d12.hpp uploads agree. Mutants: the controls.
// 17. The paths' torch light (B2, G2-G5): rt_path's TorchLight over rt_light_pdf's and rt_regir_presample's passes, over 1024
//    frames and a cloud of surfaces among walls, in and out of the cells, against the sum over all lights: the mean within
//    3 standard errors (of 16 blocks of frames; at most 0.5 %) at 29 and 128 lights, 1,000 and 9,576 of the whole list, cells of
//    0.5 m, the only ones a player has, the cells' centre 1.7 m and (128)
//    40 m up; before the cells the helper's two parts, the powers' tiles and the sky's, whose words stay as they are
//    (mutant: one part alone). The draws are the same each run; should a change put a cell past 3
//    (0.9 % by chance), judge it over 1024 other frames (1025-2048) too: past 3 again on the same side fails. A surface's
//    noise is told, with another repository's (its uniform candidates) beside it. Mutant: lights left out that do not
//    reach a cell's centre (its volume: part 12).
// 18. The torches' powers (G3, G4, R-2536) at 1, 128, 129, 9,576 and all 32,768 of the list: every MIP of light_pdf against the
//    CPU's averages (a texel past the list 0, so the last MIP holds the sum); the power tiles' picks in proportion to the powers
//    (chi-square over their 131072, |z| <= 4), each pick's weight one over its torch's share, none of power 0 picked. Mutants:
//    powers without the reach; every torch a column off; the small MIPs written before the large ones.
// 19. The last trace's lights (B1): 128 lights of the list's other half read as b4's are; and a light twice as bright as in the last
//    trace, its history M 20 counted as 4: W is 5 / 6 (the history's pick) or 5 / 3 (this trace's, in 1 / 5 of the pixels),
//    mean 1. Mutants: this trace's half read; the last light's colour this trace's (W 1 everywhere).
// 20. The reservoirs' pages (S1, R-3614; rt_di_settings.hpp DiPages): two and three as RTX Remix's own table has them, in RTXDI's own
//    ReSTIRDIContext's roles, traces left out too (CONTROL: the last output not kept); the third asked for by the gradient alone;
//    the host's lines read from rt_d3d12.hpp (CONTROL: each fault planted in their text is seen). At both turns of three pages the
//    passes leave the last trace's page as it was and carry its picks. Mutant: the shading over the history's page.
// 21. The conservative rays (B5): the initial, temporal and spatial builds trace solid surfaces alone (every query of their
//    DXIL culls the others), the shading's does not; part 15's answers the same with DI_CONSERVATIVE. Mutant: without it.
// 22. The power tiles (G4): every ReGIR call of the helper's shaders is given RegirLightTiles(); with an empty segment the
//    pick outside the cells reads slot 0 of the buffer, one light for every surface there. The empty segment's text stands
//    in RegirLightTiles alone, so RTXDI's other light picks can not take it either. Mutant: the ReSTIR PT bridge's call as
//    before R-2379's fix round (both checks catch it).
// 23. The light in two parts for NVIDIA's NRD (R-2412, rt_di_shade's DI_PAIR build) over random materials of both models,
//    the same reservoirs: matte x its colour + shine x max(0.01, F0), put together on the CPU, is the shipped build's light
//    within one step of R11G11B10; the metres to the picked point within 1 mm (or a half float's step) of the point
//    di_probe.hlsl gives; 0 and 0 without a light; the reservoirs as they were. Mutants: the metres to the lamp's centre; no
//    floor under F0; the matte light without its division by 1 - reflectance; none at a reflectance of 1; the matte light without
//    the reservoir's weight. Then real torches in the battle fog: the two parts are the shipped build's light again. Mutant: the
//    parts without the fog.
// 24. The history's tests: RTX Remix's, by the angle between the view and the floor's own plane, the light surface's normal
//    tilted off it: nine pixels from three camera places. Mutants: no cosine; the light surface's normal; no floor under
//    the cosine.
// 25. The temporal bias ray's scene: with DI_LAST_SCENE the last trace's, from the last trace's surface; without it this
//    trace's. Mutants: this trace's scene with the flag; the current surface.
// 26. The first surfaces' torch light from the whole list (R-2536, LIGHTS_ALL): powers, cells, then the initial, temporal and
//    spatial passes over a floor of 173 x 97 m among part 17's walls, each frame's list in the other half; every 16th pixel's
//    light over 512 frames, no boiling filter, against the sum over all torches with rays, within 3 standard errors (at most
//    0.5 %) at 29 (beside the tiles' lists), 128, 1,000 and 9,576 torches; no torch: no light. The halves begun the other way
//    round give the same bits; the list shuffled each frame the same mean light and history, and the same noise within 2 %.
//    Mutants: torches that reach over 12 m without a power; the ray to the last candidate's sample (planted: the library's out
//    sample keeps every candidate's, as a dxc fault once left it); shuffled with only the map back; shuffled with neither
//    (each torch another, one to one: the mean holds then, the noise does not: over 10 % more). The sun beside 3, 29 and 9,576 of
//    them, NVIDIA's set with the cells (Ultra): the same bar. Torch Light Quality's Unbiased and Ultra (rt_di_presets.hpp TorchPreset) with 29 from
//    the tiles' lists and 9,576 from the whole list, Unbiased's evenly (over 4,096 frames: 8 even tries are noisier) and Ultra's from the cells: the
//    same bar. Mutant: the weight divided by the tries twice. Medium and Fast with the shading behind the measurement: what NVIDIA lets go is told
//    among the walls; over the bare floor, where nothing is blocked, Medium keeps the bar and Fast's light lies within 2 % [OURS: it asks no
//    neighbour, and NVIDIA promises nothing for it]. Mutants: Fast's torches over 12 m without a power; its first picks a tenth too dark.
// 27. The sun in the memory (R-2545, DI_SUN): the shipped passes with NVIDIA's set for it over the floor beside 0, 3 and 29
//    torches, under a solid plate's soft shadow and cut-out cards (rays that pass them: the solid ones); every 16th pixel's
//    light over 512 frames against 1,024 points of the disk and a ray to every torch: within 0.5 % in the open sun, 1 % in the
//    soft edges, between the cards and in the shadow, three standard errors included; a frame's noise in the open at most 0.02
//    without torches (beside them it is the pick among the torches');
//    K and V as rt_di_shade.hlsl promises them, beside a torch, on a surface without a memory, on skin turned off the sun and in
//    the sky; the torches in another order each frame: the same; under a sun without light: the torches' own light and noise.
//    Mutants, each off in a mean, in a promise or over 1.2 times the noise (0.02): K kept from the frame before; K kept where a torch was; blocked light thrown out of the memory; Medium's
//    neighbours without a ray; the last sun not found; the first pick's ray exact; the last frame's ray exact; the sun's
//    colour with the game's scale left in.
// 28. A body that comes 2 cm a frame toward the sun (part 27's scene, every surface of it 2 cm lower in the last trace), with
//    0 and 29 torches: part 27's bars for the open sun, its noise too. Its last place lies inside it now, so the history's rays
//    start at this trace's place (SurfaceGone). At shadow edges that start loses up to 2 % of the light (told; RTXPT's "transient
//    bias", R-2379). Mutant: they start at the last one. The same body still: no pixel counts as moved. By 3 mm a frame with starts
//    80 degrees off the normal: every pixel does. Mutant: the start's length asked, not what it stands off the surface. A torch
//    half a metre over the coming body is seen by every pixel's history. Mutant: the torches' rays start at the last place.
// 29. The sun's bias ray with DI_LAST_SCENE: a board of cloth (not opaque, as the helper builds it) in the last trace's scene lets
//    it pass and a solid one blocks it. Mutants: cloth taken as solid; this trace's scene; the current surface.
// 30. The sun's share under red cloth: its colour (sun_share_tint) and K. Mutant: the filter instead of 1 - it.
// 31. The torches' own bits (rt_lights, a ray a torch): torches over and under a floor with a wall on it, against the geometry: every
//    torch in reach is asked, also behind the pixel's plane (the game lights bumps and grass from there); a tile's list has those
//    before the plane first. Mutants: none asked behind a flat pixel's plane; one order for all.
// 32. Importance-Sampled Torch Shadows' kept bits: a wall is put up after the first trace; 64 traces later no pixel at an edge, or with
//    its torch behind its own face, keeps the old light, still and in a pan. Mutant: the picks weighed by the pixel's normal.
// 37. The same for a light for its shadow alone (a spot light: colour 0, its brightness in w, RT_LIGHT_SHADOW_ONLY) beside three
//    torches: a wall that goes away and one that is put up; 64 traces later its shadow has followed. CONTROLS: sent without the bit, as
//    before (its shadow stands still); the brightness not read. A list without such a light: every word as before the bit was known.
// 33. A spatial neighbour past the picture's edge is the pixel mirrored there (RTXDI FullSample). Mutant: held at the edge.
// 36. The torches against their tile's box first (rt_lights): every word as with every torch asked by every pixel, in all its builds, also
//    where the rays start past a hidden sheet. Mutants: the box not grown, too short a reach, half of the torches, places below 0
//    out of order, a corner left out, one lane's place for the wave's. TW_RT_DI_BEFORE=<repository>: its shader's words beside them.
// 37. Another eye than the last trace's (trace_step): the last trace's scene stands from its own eye, the kept places and lights are moved to this
//    trace's. The bias ray and the sun's give part 25's and 29's answers. Mutants: a ray's start left where it is, or moved the wrong way; the kept
//    light moved the wrong way.
// 38. The motion the temporal pass gets (DiMotion) between two cameras, against both projections without a jitter in doubles [NV: RTXDI FullSample
//    GBufferHelpers.hlsli:31-59], with the pictures' jitters in the cameras' rows and beside them; none behind the last camera. Mutants: this
//    picture's jitter kept; the rows' kept; turned round; without the depth's change.
// 39. NRD's history confidence (R-2760, rt_di_gradient and rt_di_confidence) over the last picture's blocks: a floor and a wall, 29 torches,
//    512 x 512, against every torch summed on both sides through the same blur (di_probe.hlsl PROBE_GRADIENT). U-1 nothing changes, still and
//    in a pan with a walk: at least .999 on 99.9 % of the lit blocks; U-2 a torch leaves while the camera pans 60 pixels, U-3 one comes on: the
//    area under .5 is the exact one to 90 %; U-3 in a walk of 1 m, of the blocks still in the picture: ours has 90 % of the exact area and 80 % of
//    ours lies in it; U-4 a torch half as bright, a board before one: the mean within .05;
//    U-5 a box that moves 5 cm a frame: the ground 3 m off it at least .95; U-7 light that is not finite: no such confidence; U-8 every torch
//    leaves: under .01; U-9 with the last trace's scene kept, a board before a torch leaves: 90 % and 80 % too; U-1 and U-4 stay. Mutants: the eye of
//    today for last surfaces; today's reservoirs for the last pick; the result at today's pixels; today's side left out; the last camera's
//    depth; no ray; this trace's scene for both picks; the last one for both; the check of finite light left out; "no torch" by the index alone;
//    two reservoir pages; three that take no turns.
// 40. Two reservoir pages against three over part 39's scene, 12 frames: still, a pan with a walk, a torch that leaves, a cut, a trace left
//    out. Every frame's reservoirs and light byte for byte, with both reuse passes, without the temporal one and without the spatial one.
//    Mutants, on two pages: the spatial pass writes the scratch page, the shading reads it, the initial or the temporal pass writes the
//    history's.
// 41. The sky in the memory (R-2545, DI_SKY) beside the sun and 0, 3 and 29 torches, without its map by RTXDI's surface ray alone (rt_di_presets.hpp
//    SurfaceRayAlone), with it by a try of the map's tiles (rt_sky_tiles.hlsl) too:
//    di_sky's mean within 0.5 %, over the frames that three standard errors within 0.5 % need, of the game's own ambient on an open floor (OpenSky, by its
//    formula) and of 1,024 cosine rays a pixel beside a low wall, under cut-out cards and on skin turned off the ground's normal; a surface without a
//    memory gets it by its own ray. The sun's and the torches' light beside it: the same bar. No sky where nothing stands. The sky by the
//    learned scale and by the game's. A roof at 40 m over a reach of 25 m: an open sky. 8 frames without the sky and one with it, over and over:
//    that one is right. A body that comes 2 cm a frame toward the sky: right, no noisier. The floor, and the cloth, by their
//    drawn triangles, a sheet seen from behind on the surfaces without a memory: right, from the drawn place. Mutants: the sky joined twice; its index the sun's; the last
//    request always told to have had it; the exact ray, or the memory's, without the reach; its history not counted as moved; the
//    receiver's cosine left out; a wrong density in the target; the own ray without the receiver's scale; a drawn place kept as a 1,
//    which its readers take for a metre; the sheet seen from behind left as it is; a solid's rule on cloth.
//    NVIDIA room: her plain grey room under a sky, through the whole helper, once the sun is in this memory. None for the four passes alone: RTXPT's
//    RegressionTesting, RTXDI's FullSample, vk_gltf_renderer and Khronos' rooms each draw with a whole program and show no light memory by itself.
//    The map (rt_env.hlsli) in both its forms: as it is, with a lobe of 40 times the sky around it, and in the Game's Look: the same bars against
//    the same rays, and in the first the try beside the ray less noisy than the ray alone; the try in every second frame alone (OP-559); on cloth. The
//    tiles: 131,072 picks of the bright map against its importance (chi-square over 32 x 32 blocks of it, |z| <= 4), each pick's number one over
//    its texel's share, no word beside their part of the buffer written; the next frame's hold under 1 % of the same (mutant: the frame left out of
//    their random numbers). With nothing but that sky the try has to take a quarter of the ray's noise away (mutant: the importance turned half
//    round for picks and chances alike, right in the mean). A black map: no sky, no NaN, the sun and the torches as ever. Mutants: the game's cube
//    in its place; a NaN written where no sky comes. Others: the tiles' walk without the importance's MIPs; the sample's density a whole sphere's, in
//    every frame and, as FullSample has it, in those without the map's try; the map's chance 1 for the surface ray; the map's pick joined twice, or
//    not at all; its tiles read from the torches' part; never made; made of another map, which the look at the tiles alone sees too.
//    And on ground under the pick's least colour (base colour 40 of 255), with 3 torches, sun and sky: the same means. Mutants, each off in a mean: the
//    history weighed by the real colour, the other passes by the least; the least colour in the shading too.
//    TW_RT_DI_BEFORE=<repository>: its four passes give the same bits without DI_SKY.
//    And on cloth that light goes through (LIGHT_SURFACE_SHEET), the floor itself, open above and below, half of the 29 torches under it: the sky is
//    t x the one below + (1 - t) x the one above, by the game's formula; the torches as sheet_truth.hlsli has them; the sun the front's. Also as it
//    comes 2 cm a frame. Mutants, one a place: the torches' front whole; last frame's ray from behind started in front; the drawn sky ray from
//    the front; the draw from behind refused; the sky of a surface without a memory the front's, whole. (Ours, not NVIDIA's test: the mark, the split
//    beside the game's own sun, and the draw from behind, which NVIDIA's bridges refuse.)
//    And on cloth whose drawn normal leans 37 degrees past the far side, so that each ray starts on the camera's side of a normal that points away
//    from it; and on cloth with places from the eye between cards 4 mm over and 4 mm under it, where a ray that starts as far off as a torch's is past
//    the cards: the sky is 1,024 rays a side, each from its own side, off by the paths' step. Mutants: the start by the light's side alone; the sky
//    behind as far off as the torches there. Last frame's ray from behind started in front costs no light, only the reuse (RTXDI then weighs as if the
//    history knew no such light): judged by its noise, on cloth whose light sky is the one below. (Ours, not NVIDIA's test: which of our two starts a ray has; RTXPT, RTXDI and RTX Remix ship none.)
//    And with DI_SUN_SHEETS, the sun under that floor and 3 torches on its two sides: K times both sides' light of the sun beside the torches, the same bar.
// 42. rt_lights' DI build on that cloth, by the guides' mark: its pixels are the memory's with one torch in reach too, and of 40 torches its tiles
//    list the first 32, those behind it among them; a solid beside it as ever; without the request's flag all are solids. Mutants: a cloth
//    with one torch left to the game; the torches behind it listed last.
// 43. The matte colour counts as 0.2 or more in the pick's target alone, as RTX Remix has it [NV: RtxdiApplicationBridge.slangh:879]: squares of 8 x 8
//    pixels, base colour 40 and 100 of 255 in turns on slm, reflectance 77 and 128, 25 and 45 on skin, else alike, under one torch 6 m up and aside, then
//    under the sun alone, then under a sky of one colour alone, the four passes over 32 frames: every reservoir's weight is 1 within 0.01, for the
//    reuse finds no pixel whose colour changes the target; and each square's light is that weight times the game's light on its real colour, within
//    one step of a half float; squares just over it (120 and 160, 54 and 90) must differ. Mutants: the colour as it is; the sun by the real one; the
//    sky by the real one; slm's least not for a squared colour, or before its reflectance; the least colour twice as high; the least colour in the
//    shading too. (NVIDIA room: none. Which colour one
//    function of ours reads can't be asked by a picture; looked at: RTXDI's Cornell box and Arcade, RTXPT's convergence-test, Khronos' point light rooms.)
// 44. The sun on that cloth (DI_SUN_SHEETS), a thin sheet that the rays meet where the floor was, no torch, one frame, the sun above it, under it and
//    low under it: K 1 each time, no colour of the sheet's own, and its share, 89 of 255, in the filter's alpha, also without a light model; on skin alpha 0.
//    Without the flag as before: K 1 above, 0 under it, alpha 0. Mutants, all with the low sun (the start's step
//    toward a high one alone brings the ray past the sheet): the memory asks the front alone; the rays start in front whichever
//    side the sun is on (the cloth's filter is taken twice); the share left out of the alpha. (NVIDIA room: Khronos DiffuseTransmissionTest, Teacup and Plant looked at, they
//    hold the same split; none hands a share to another program's sun draw.)
// 48. What a kept start holds beside its offset (R-3372, rt_di_surface.hlsli AtDrawnPlace) at 64 distances of 0.1 m to 10 km: the distance with its sign
//    turned is a drawn place; the distance itself and the sky's step off it, along the normal or, below 0, toward the camera, are none. Mutant: the sign alone.
//    (NVIDIA room: none, one function of ours over numbers.)
// 35. The drawn triangle (R-2725, rt_scene.hlsli DrawnFace) over a wall of one sheet 400 m before the eye (a ray leaves 6 mm off it), 3 frames with their history:
//    its G-buffer normal 60 degrees off toward a torch 5 m to that side, 1 m behind the wall: no light at any pixel, 1 m before it: today's within 1 %, in
//    RTXDI's passes and in rt_lights' bits. A plant's card (which no torch's ray meets), its normal 70 degrees off: the torch behind it gives no shine and
//    today's matt light, before it both as today, in both builds and for a real torch. The wall under the sun 10 degrees behind its plane and before it: wholly lit,
//    by the memory's ray and by the trace's own: the ray decides, not the triangle. The last trace's normals: with them the history counts as today, without
//    them there is none, in the torches' own slice and in the Light Bounce's (PATH_AMBIENT_KEPT). The wall coming up between two traces by a quarter of a ray's step
//    (1.5 mm): still, by 5 and by 12 mm: every pixel's history counts as moved, and in all of them it sees a torch over the wall; its light is today's. A still wall
//    4 m from the eye, both traces' places with float32's noise 900 m from the map's middle: no pixel counts as moved.
//    Mutants: both of the torches' rules left out (each alone keeps the light out); no rule in rt_lights; the shine not hidden; the kept
//    start not marked as a place; the sun asked as a torch is; the start always on the eye's side; the last normals of another slice, in either slice; the
//    depth's error between drawn places; a step 256 times as long; nothing for float32's noise.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <RTXDI Include folder> [<another repository: its noise>]
// 45. The final ray's answer (rt_di_shade, both builds): over random reservoirs, half of the floor under a board, each of Torch Light
//    Quality's sets and each switch alone give RTXDI's own rule (written once more here) bit for bit: a kept answer to 4 frames and under
//    16 pixels, blocked light thrown out with its count kept, nothing stored by the sets that read none, a kept answer's light 0 for
//    NRD's history confidence. From Standard to Medium no pixel is dark. Mutants: one for each of these; CONTROL: the history kept.
// 46. The smoke before a first surface's sky in the memory (rt_di_shade.hlsl StoreSky), in part 41's frame: two sheets of smoke over all of it leave
//    (1 - .625) x (1 - .25) of the sky's light, also on skin and without a memory; a sheet that stands beside the picture, under a sky alike all
//    round, takes .625 of half of it from level ground. Part 41's bar, .5 %; the torches' and the sun's light beside it stay. Mutants: the smoke left
//    out; its ray the other way; along the surface's normal in place of the sky's own direction.
// 47. What a surface's shine leaves of the memory's matte light beside unified paths (LOBE_SHARES, DiMatteLeft), in part 41's frame: smooth plastic,
//    cloth with a shine, half metal, skin and surfaces without a memory, under a sky alike all round and two real torches beside one with the game's look.
//    The sky against ../tw_lobe_shares.hpp's sum for such a sky (the light's half and its mean go out: 1 - the shine at the view; from behind cloth
//    1 - Fresnel), .5 % as part 41's; the torches against every torch with DiMatteLeft's share, which tw_torch_real part 8 judges. di_sky.w says 1 where
//    the share is in, 0 without a memory. Mutants: the sky's share left out, twice, on the other side; skin's rules for the sky and for a torch changed for each other; the torch's left out; on
//    its shine too; on the lamp with the game's look; the mark left out, or written without a memory.
//    NVIDIA room: tools\nvsdk's rooms have no lamp whose matte light stands alone; a polished floor with one far lamp is R-2386's row 8.
// TW_RT_DI_ONLY=39: parts 0, 39 and 40 alone; =41: parts 0, 41, 42, 44, 46 and 47 alone; =43: parts 0 and 43 alone; =45: parts 0 and 45 alone; =46: parts 0, 42 and 46
// alone; =47: parts 0, 42 and 47 alone; =rest: every part but 39 to 42, 44, 46 and 47.
#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

#include <Rtxdi/DI/ReSTIRDI.h>
#include <Rtxdi/DI/ReSTIRDIParameters.h>
#include <Rtxdi/LightSampling/RISBufferSegmentAllocator.h>
#include <Rtxdi/ReGIR/ReGIR.h>
#include <Rtxdi/RtxdiUtils.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_bridge.h"
#include "../../src/games/twattila/dlaa_helper/rt_di_settings.hpp"
#include "../../src/games/twattila/dlaa_helper/rt_lobe_weight.h"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "../tw_drawn_normal.hpp"
#include "../tw_lobe_shares.hpp"
#include "../tw_resource_pool.hpp"
#include "../tw_shader_cache.hpp"
#include "../tw_smoke_scene.hpp"
#include "../tw_translate_ahead.hpp"

using Microsoft::WRL::ComPtr;

namespace {

// The floor's pixels: the game's 4K view (R-631), 480 x 270 tiles of the game's 8 x 8 pixels (rt_light_tiles.hlsli).
constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t TILE = 8;
constexpr uint32_t TILES_X = WIDTH / TILE;
constexpr uint32_t TILES_Y = HEIGHT / TILE;
// The floor the same 3.2 m wide as the 64-pixel floor at 5 cm before (its pixels square, 1.8 m deep): every pixel within
// the lights' reach (20 m) as then.
constexpr float SPACING = 3.2f / WIDTH;
constexpr uint32_t LIGHTS = 40;
constexpr uint32_t FRAMES = 16;
constexpr uint32_t OFFSETS = 1024;
constexpr uint32_t MASK_ROWS = HEIGHT + TILES_Y * 2;  // the pixels, then the tiles' lists (dlaa_bridge.h LightTileRows)
constexpr uint32_t RECONSTRUCTED = 256u;
constexpr uint32_t DI_HISTORY = 1u;
// The history that counts, whatever M the last trace's reservoirs hold (20 here): RTX Remix's [NV: dxvk-remix
// src\dxvk\rtx_render\rtx_rtxdi_rayquery.h:95], as DiTemporalParameters.
constexpr double HISTORY_FRAMES = 4.0;
constexpr uint32_t DI_BIAS_SHIFT = 1u;
constexpr uint32_t DI_NO_TEMPORAL = 8u;
constexpr uint32_t DI_NO_SPATIAL = 16u;
constexpr uint32_t DI_LAST_SCENE = 512u;
constexpr UINT LAST_SCENE_REGISTER = 15;          // rt_scene.hlsli scene_previous
constexpr UINT GRADIENT_LAST_SCENE_REGISTER = 47;  // rt_di_gradient.hlsl's, which meets the smoke at t15

// The reservoirs' arrays in the test's buffer; the passes' own are `arrays()`: three with the last output in 0, so the history is 0, the
// shading's 1, the initial and temporal passes' 2; part 20 turns them, part 40 has two.
constexpr uint32_t ARRAYS = rtxdi::c_NumReSTIRDIReservoirBuffers;

// A binding by name: its resource, the view's format, for buffers its elements and stride, for textures the MIP written and
// the MIPs read.
struct Bound {
  ID3D12Resource* resource = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  UINT elements = 1;
  UINT stride = 0;
  UINT mip = 0;
  UINT mips = 1;
};

// A torch of the whole list (dlaa_bridge.h RtLight, rt_scene.hlsli ListedLight), the room of a trace's list, no such torch.
struct ListedTorch {
  std::array<float, 3> place;
  float reach;
  std::array<float, 3> colour;
  uint32_t kind;
};
constexpr uint32_t LISTED_ROOM = 32768;
constexpr uint32_t NO_TORCH = 0xFFFFFFFFu;

// A shader's build: its file in the helper's folder, more defines and a mutant's change (`from`, once, to `to` in the
// file named `file`), with a second one in another file where one text is not enough.
struct Shader {
  std::wstring file;
  std::vector<std::wstring> defines = {L"PATH_DI"};
  struct Mutant {
    std::wstring file;
    std::string from;
    std::string to;
  };
  Mutant mutant = {};
  Mutant second = {};
  std::string repository = {};  // empty: the repository under test
  std::wstring include = {};    // one more folder of its includes
};

// DXC's own include handler, the mutant's files changed.
class Includes final : public IDxcIncludeHandler {
 public:
  Includes(IDxcUtils* utils, IDxcIncludeHandler* files, const Shader& shader) : utils_(utils), files_(files), shader_(shader) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    const HRESULT loaded = files_->LoadSource(name, source);
    return SUCCEEDED(loaded) ? Change(name, source) : loaded;
  }
  // `source` (the file `name`) with the mutant's changes if it is one of their files.
  HRESULT Change(std::wstring_view name, IDxcBlob** source) {
    const HRESULT first = Change(shader_.mutant, name, source, &applied_);
    return SUCCEEDED(first) ? Change(shader_.second, name, source, &second_applied_) : first;
  }
  HRESULT Change(const Shader::Mutant& mutant, std::wstring_view name, IDxcBlob** source, bool* applied) {
    if (mutant.file.empty() || !name.ends_with(mutant.file)) return S_OK;
    std::string text(static_cast<const char*>((*source)->GetBufferPointer()), (*source)->GetBufferSize());
    std::erase(text, '\r');
    const size_t at = text.find(mutant.from);
    if (at == std::string::npos || text.find(mutant.from, at + 1) != std::string::npos) {
      std::printf("mutant: its text is not once in %ls\n", mutant.file.c_str());
      return E_FAIL;
    }
    text.replace(at, mutant.from.size(), mutant.to);
    ComPtr<IDxcBlobEncoding> changed;
    const HRESULT made = utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &changed);
    if (FAILED(made)) return made;
    (*source)->Release();
    *source = changed.Detach();
    *applied = true;
    return S_OK;
  }
  [[nodiscard]] bool Applied() const {
    return (applied_ || shader_.mutant.file.empty()) && (second_applied_ || shader_.second.file.empty());
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
    if (id != __uuidof(IDxcIncludeHandler) && id != __uuidof(IUnknown)) return E_NOINTERFACE;
    *object = this;
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }  // on the stack of the build that uses it
  ULONG STDMETHODCALLTYPE Release() override { return 1; }

 private:
  IDxcUtils* utils_;
  IDxcIncludeHandler* files_;
  const Shader& shader_;
  bool applied_ = false;
  bool second_applied_ = false;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI Include folder> [<another repository>]\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
  const std::string rtxdi = argv[3];
  int failures = 0;
  const auto text_of = [](const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::erase(text, '\r');
    return text;
  };
  const std::string helper = repository + "\\src\\games\\twattila\\dlaa_helper\\";
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(tw_test::CreateCompiler(dxc_create, dxc_folder, &compiler)));
  ComPtr<IDxcIncludeHandler> includes;
  CHECK(SUCCEEDED(utils->CreateDefaultIncludeHandler(&includes)));

  // TW_TEST_DEBUG_LAYER=1: Direct3D's checks, for the first run of a new pass; their errors are said at the end and fail it.
  const bool checked = GetEnvironmentVariableA("TW_TEST_DEBUG_LAYER", nullptr, 0) != 0;
  if (ComPtr<ID3D12Debug> debug; checked) {
    CHECK(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))));
    debug->EnableDebugLayer();
  }
  ComPtr<ID3D12Device5> device;
  CHECK(SUCCEEDED(tw_test::CreateDevice(&device)));
  D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
  CHECK(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5))));
  CHECK(options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1);
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList4> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  uint64_t fence_value = 0;
  const auto execute = [&]() {
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    return device->GetDeviceRemovedReason() == S_OK;
  };
  tw_test::ResourcePool pool;
  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    if (heap != D3D12_HEAP_TYPE_DEFAULT) return pool.Buffer(device.Get(), size, heap);
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>(size, 256), .Height = 1,
                                      .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto upload = [&](const void* data, size_t size) {
    ComPtr<ID3D12Resource> resource = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    void* mapped = nullptr;
    resource->Map(0, nullptr, &mapped);
    std::memcpy(mapped, data, size);
    resource->Unmap(0, nullptr);
    return resource;
  };
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t slices = 1, uint16_t mips = 1) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = slices,
                                      .MipLevels = mips, .Format = format, .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  std::vector<ComPtr<ID3D12Resource>> staging;
  const auto fill = [&](ID3D12Resource* target, const void* data, uint32_t texel_size, uint32_t subresource = 0) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, subresource, 1, 0, &footprint, nullptr, nullptr, &total);
    const size_t row_bytes = size_t{footprint.Footprint.Width} * texel_size;
    std::vector<uint8_t> rows(total);
    for (uint32_t y = 0; y < footprint.Footprint.Height; ++y) {
      std::memcpy(rows.data() + y * footprint.Footprint.RowPitch, static_cast<const uint8_t*>(data) + y * row_bytes, row_bytes);
    }
    staging.push_back(upload(rows.data(), rows.size()));
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = subresource};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
  };
  const auto read_texture = [&](ID3D12Resource* source, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    ComPtr<ID3D12Resource> readback = buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::vector<uint8_t> texels(static_cast<size_t>(desc.Width) * desc.Height * texel_size);
    if (!execute()) return texels;
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(texels.data() + y * desc.Width * texel_size, static_cast<const uint8_t*>(mapped) + y * footprint.Footprint.RowPitch, desc.Width * texel_size);
    }
    readback->Unmap(0, nullptr);
    return texels;
  };
  // `size` bytes of a buffer from `offset` (one reservoir array of the three: 265 MB at 4K).
  const auto read_buffer = [&](ID3D12Resource* source, uint64_t offset, uint64_t size) {
    ComPtr<ID3D12Resource> readback = buffer(size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    list->CopyBufferRegion(readback.Get(), 0, source, offset, size);
    std::vector<uint8_t> bytes(size);
    if (!execute()) return bytes;
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    std::memcpy(bytes.data(), mapped, size);
    readback->Unmap(0, nullptr);
    return bytes;
  };

  // A scene of triangles (opaque, the solids' mask), three vertices each.
  struct Scene {
    ComPtr<ID3D12Resource> vertices;
    ComPtr<ID3D12Resource> cut_outs;
    ComPtr<ID3D12Resource> blas;
    ComPtr<ID3D12Resource> instances;
    ComPtr<ID3D12Resource> tlas;
  };
  // `cut_outs`: triangles of a second geometry that is not opaque (the solid rays pass it).
  const auto make_scene = [&](std::span<const std::array<float, 3>> triangles, Scene* scene, std::span<const std::array<float, 3>> cut_outs = {}) {
    scene->vertices = upload(triangles.data(), triangles.size_bytes());
    std::array<D3D12_RAYTRACING_GEOMETRY_DESC, 2> geometry = {};
    geometry[0] = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = static_cast<UINT>(triangles.size()),
                      .VertexBuffer = {.StartAddress = scene->vertices->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
    geometry[1] = geometry[0];
    if (!cut_outs.empty()) {
      scene->cut_outs = upload(cut_outs.data(), cut_outs.size_bytes());
      geometry[1].Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
      geometry[1].Triangles.VertexCount = static_cast<UINT>(cut_outs.size());
      geometry[1].Triangles.VertexBuffer.StartAddress = scene->cut_outs->GetGPUVirtualAddress();
    }
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS bottom = {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                                                                         .NumDescs = (cut_outs.empty() ? 1u : 2u),
                                                                         .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = geometry.data()};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bottom_sizes = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&bottom, &bottom_sizes);
    scene->blas = buffer(bottom_sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                         D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceID = 0, .InstanceMask = 0x01, .AccelerationStructure = scene->blas->GetGPUVirtualAddress()};
    instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
    scene->instances = upload(&instance, sizeof(instance));
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS top = {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 1,
                                                                      .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                                                      .InstanceDescs = scene->instances->GetGPUVirtualAddress()};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO top_sizes = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&top, &top_sizes);
    scene->tlas = buffer(top_sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                         D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const ComPtr<ID3D12Resource> scratch = buffer(std::max(bottom_sizes.ScratchDataSizeInBytes, top_sizes.ScratchDataSizeInBytes), D3D12_HEAP_TYPE_DEFAULT,
                                                  D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bottom_build = {.DestAccelerationStructureData = scene->blas->GetGPUVirtualAddress(),
                                                                             .Inputs = bottom,
                                                                             .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&bottom_build, 0, nullptr);
    const D3D12_RESOURCE_BARRIER built = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = scene->blas.Get()}};
    list->ResourceBarrier(1, &built);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC top_build = {.DestAccelerationStructureData = scene->tlas->GetGPUVirtualAddress(), .Inputs = top,
                                                                          .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&top_build, 0, nullptr);
    return execute();
  };
  // Every part's scene but 17's: the floor (y = 0).
  std::vector<std::array<float, 3>> triangles = {{-100.f, 0.f, -100.f}, {100.f, 0.f, -100.f}, {100.f, 0.f, 100.f},
                                                 {-100.f, 0.f, -100.f}, {100.f, 0.f, 100.f}, {-100.f, 0.f, 100.f}};
  Scene floor_scene;
  CHECK(make_scene(triangles, &floor_scene));
  ID3D12Resource* scene_tlas = floor_scene.tlas.Get();
  ID3D12Resource* smoke_tlas = nullptr;            // at `smoke_scene`; none: the scene's
  ID3D12Resource* last_scene_tlas = nullptr;       // at `last_scene_register`; none: the scene's
  UINT last_scene_register = LAST_SCENE_REGISTER;  // where the host puts it for the pass; the other register has the scene's

  // The floor's pixels: SPACING (3.2 m / 3840, 0.83 mm) apart, the camera 6 m over its middle; the light surface slm
  // everywhere (normal up, gloss 0.5, a grey albedo, reflectance 0.04, white specular).
  const float camera[3] = {1.6f, 6.f, 0.9f};
  std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
  std::vector<std::array<uint32_t, 4>> surface(size_t{WIDTH} * HEIGHT);
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) {
      const float world[3] = {(x + 0.5f) * SPACING, 0.f, (y + 0.5f) * SPACING};
      const float depth = std::sqrt((world[0] - camera[0]) * (world[0] - camera[0]) + camera[1] * camera[1] + (world[2] - camera[2]) * (world[2] - camera[2]));
      positions[size_t{y} * WIDTH + x] = {world[0], world[1], world[2], depth};
      surface[size_t{y} * WIDTH + x] = {128u | (255u << 8) | (128u << 16) | (128u << 24), 180u | (180u << 8) | (180u << 16) | (10u << 24), 0x00FFFFFFu, 1u};
    }
  }
  std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
  sun[1] = {camera[0], camera[1], camera[2], 1.f};
  sun[2] = {1.f, 1.f, 1.f, 0.004f};  // the game's HDR diffuse scale
  // Each tile's list: 1 to 32 of the lights, drawn without repeats, in the lights' order.
  std::mt19937 random(1117);
  std::vector<std::vector<uint32_t>> tile_lists(TILES_X * TILES_Y);
  for (auto& tile_list : tile_lists) {
    std::vector<uint32_t> all(LIGHTS);
    for (uint32_t light = 0; light < LIGHTS; ++light) all[light] = light;
    std::shuffle(all.begin(), all.end(), random);
    all.resize(1 + (random() % 32));
    std::sort(all.begin(), all.end());
    tile_list = all;
  }
  // The mask: the pixels' words 0 (DI pixels), each tile's 8 words of bytes below them; the members (128 bits a tile).
  const auto mask_and_members = [&](bool members_off, std::vector<uint32_t>* mask, std::vector<std::array<uint32_t, 4>>* members) {
    mask->assign(size_t{WIDTH} * MASK_ROWS, 0u);
    members->assign(TILES_X * TILES_Y, {0u, 0u, 0u, 0u});
    for (uint32_t ty = 0; ty < TILES_Y; ++ty) {
      for (uint32_t tx = 0; tx < TILES_X; ++tx) {
        const auto& tile_list = tile_lists[ty * TILES_X + tx];
        for (uint32_t word = 0; word < 8; ++word) {
          uint32_t bytes = 0xFFFFFFFFu;
          for (uint32_t byte = 0; byte < 4; ++byte) {
            const uint32_t slot = word * 4 + byte;
            if (slot < tile_list.size()) bytes = (bytes & ~(0xFFu << (byte * 8))) | (tile_list[slot] << (byte * 8));
          }
          (*mask)[size_t{HEIGHT + ty * 2 + (word >> 2)} * WIDTH + tx * 4 + (word & 3)] = bytes;
        }
        for (const uint32_t light : tile_list) (*members)[ty * TILES_X + tx][light >> 5] |= 1u << (light & 31);
        if (members_off) (*members)[ty * TILES_X + tx] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
      }
    }
  };

  ComPtr<ID3D12Resource> positions_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  ComPtr<ID3D12Resource> last_positions_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  ComPtr<ID3D12Resource> surface_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
  ComPtr<ID3D12Resource> previous_surface_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
  ComPtr<ID3D12Resource> mask_texture = texture(WIDTH, MASK_ROWS, DXGI_FORMAT_R32_UINT);
  std::array<ComPtr<ID3D12Resource>, 2> history_textures = {texture(WIDTH, MASK_ROWS, DXGI_FORMAT_R32_UINT), texture(WIDTH, MASK_ROWS, DXGI_FORMAT_R32_UINT)};
  ComPtr<ID3D12Resource> members_texture = texture(TILES_X, TILES_Y, DXGI_FORMAT_R32G32B32A32_UINT);
  std::array<ComPtr<ID3D12Resource>, 2> light_textures = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT)};
  // The two parts' build's (DI_PAIR): NRD's own two inputs in the helper.
  std::array<ComPtr<ID3D12Resource>, 2> pair_textures = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT)};
  // Each DI pixel's ray origin (rt_rtxdi_bridge.hlsli di_origin: rt_di_initial writes this trace's, by parity).
  std::array<ComPtr<ID3D12Resource>, 2> origin_textures = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT)};
  const RTXDI_ReservoirBufferParameters layout = rtxdi::CalculateReservoirBufferParameters(WIDTH, HEIGHT, rtxdi::CheckerboardMode::Off);
  const uint64_t array_bytes = uint64_t{layout.reservoirArrayPitch} * sizeof(RTXDI_PackedDIReservoir);
  ComPtr<ID3D12Resource> reservoirs = buffer(array_bytes * ARRAYS, D3D12_HEAP_TYPE_DEFAULT,
                                             D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  // The torches' whole list, this trace's half and the last trace's (t32), and its two maps (t33): written here between the passes.
  const ComPtr<ID3D12Resource> torch_list = buffer(sizeof(ListedTorch) * LISTED_ROOM * 2, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
  const ComPtr<ID3D12Resource> torch_maps = buffer(sizeof(uint32_t) * LISTED_ROOM * 2, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
  ListedTorch* list_written = nullptr;
  uint32_t* maps_written = nullptr;
  CHECK(SUCCEEDED(torch_list->Map(0, nullptr, reinterpret_cast<void**>(&list_written))));
  CHECK(SUCCEEDED(torch_maps->Map(0, nullptr, reinterpret_cast<void**>(&maps_written))));
  const std::map<std::string, Bound> list_bound = {{"lights_all", {torch_list.Get(), DXGI_FORMAT_UNKNOWN, LISTED_ROOM * 2, sizeof(ListedTorch)}},
                                                   {"light_maps", {torch_maps.Get(), DXGI_FORMAT_R32_UINT, LISTED_ROOM * 2}}};
  std::array<uint8_t, OFFSETS * 2> offset_bytes = {};
  rtxdi::FillNeighborOffsetBuffer(offset_bytes.data(), OFFSETS, ReSTIRDI_SpatialSamplingMode::StratifiedLowDiscrepancy);
  std::array<float, OFFSETS * 2> offset_floats = {};
  for (size_t index = 0; index < offset_bytes.size(); ++index) offset_floats[index] = static_cast<float>(static_cast<int8_t>(offset_bytes[index])) / 127.f;
  ComPtr<ID3D12Resource> offsets = buffer(sizeof(offset_floats), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  ComPtr<ID3D12Resource> offsets_upload = upload(offset_floats.data(), sizeof(offset_floats));
  list->CopyBufferRegion(offsets.Get(), 0, offsets_upload.Get(), 0, sizeof(offset_floats));
  const D3D12_RESOURCE_BARRIER offsets_ready = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                                .Transition = {.pResource = offsets.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                               .StateBefore = D3D12_RESOURCE_STATE_COPY_DEST, .StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
  list->ResourceBarrier(1, &offsets_ready);
  const std::vector<uint32_t> zero_history(size_t{WIDTH} * MASK_ROWS, 0u);
  fill(positions_texture.Get(), positions.data(), 16);
  std::vector<std::array<float, 4>> last_positions = positions;
  for (auto& last : last_positions) {
    last[0] += 10000.f;
    last[3] *= 3.f;
  }
  fill(last_positions_texture.Get(), last_positions.data(), 16);
  fill(sun_texture.Get(), sun.data(), 16);
  fill(surface_texture.Get(), surface.data(), 16);
  fill(previous_surface_texture.Get(), surface.data(), 16);
  fill(history_textures[0].Get(), zero_history.data(), 4);
  fill(history_textures[1].Get(), zero_history.data(), 4);
  CHECK(execute());

  // A pass: its shader with PATH_DI as build.ps1 builds it; every binding by its reflection (the root a table of them).
  struct Pass {
    ComPtr<ID3D12ShaderReflection> reflection;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12DescriptorHeap> heap;
    std::map<std::string, ComPtr<ID3D12Resource>> constants;
    std::map<std::string, uint8_t*> mapped;
    std::string disassembly;
  };
  const std::wstring rtxdi_wide(rtxdi.begin(), rtxdi.end());
  const auto make_pass = [&](const Shader& shader, Pass* pass) {
    const std::string& root = shader.repository.empty() ? repository : shader.repository;
    const std::wstring path = std::wstring(root.begin(), root.end()) + L"\\src\\games\\twattila\\dlaa_helper\\" + shader.file;
    ComPtr<IDxcBlobEncoding> file;
    if (FAILED(utils->LoadFile(path.c_str(), nullptr, &file))) return false;
    ComPtr<IDxcBlob> source = file;
    Includes handler(utils.Get(), includes.Get(), shader);
    if (FAILED(handler.Change(shader.file, source.GetAddressOf()))) return false;
    std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", L"cs_6_5", L"-E", L"main", L"-O3", L"-D", L"PATH_REGIR", L"-I", rtxdi_wide.c_str()};
    for (const std::wstring& define : shader.defines) arguments.insert(arguments.end(), {L"-D", define.c_str()});
    if (!shader.include.empty()) arguments.insert(arguments.end(), {L"-I", shader.include.c_str()});
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), &handler, IID_PPV_ARGS(&result));
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("compile failed: %s\n", (errors != nullptr) ? errors->GetStringPointer() : "");
      return false;
    }
    if (!handler.Applied()) {
      std::printf("mutant: %ls or %ls was not read\n", shader.mutant.file.c_str(), shader.second.file.c_str());
      return false;
    }
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection_blob;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection_blob), nullptr);
    const DxcBuffer reflection_buffer = {.Ptr = reflection_blob->GetBufferPointer(), .Size = reflection_blob->GetBufferSize()};
    if (FAILED(utils->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&pass->reflection)))) return false;
    const DxcBuffer object_buffer = {.Ptr = object->GetBufferPointer(), .Size = object->GetBufferSize()};
    ComPtr<IDxcResult> disassembled;
    ComPtr<IDxcBlobUtf8> text;
    if (SUCCEEDED(compiler->Disassemble(&object_buffer, IID_PPV_ARGS(&disassembled)))) disassembled->GetOutput(DXC_OUT_DISASSEMBLY, IID_PPV_ARGS(&text), nullptr);
    if (text != nullptr) pass->disassembly.assign(text->GetStringPointer(), text->GetStringLength());
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    UINT descriptors = 0;
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) {
        samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .MaxLOD = D3D12_FLOAT32_MAX, .ShaderRegister = bind.BindPoint,
                            .RegisterSpace = bind.Space});
        continue;
      }
      D3D12_DESCRIPTOR_RANGE_TYPE type = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      if (bind.Type == D3D_SIT_CBUFFER) type = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
      if (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) type = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
      ranges.push_back({.RangeType = type, .NumDescriptors = std::max(bind.BindCount, 1u), .BaseShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space,
                        .OffsetInDescriptorsFromTableStart = descriptors});
      descriptors += std::max(bind.BindCount, 1u);
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 1, .pParameters = &table, .NumStaticSamplers = static_cast<UINT>(samplers.size()),
                                                 .pStaticSamplers = samplers.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> root_errors;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))) return false;
    if (FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&pass->root)))) return false;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = pass->root.Get(),
                                                             .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    if (FAILED(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pass->pipeline)))) return false;
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = std::max(descriptors, 1u),
                                                  .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    return SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&pass->heap)));
  };
  // The views: `bound` by name (an array's elements as name[i]), the torches' list, the rest null; the cbuffers as zeros.
  const auto bind_pass = [&](Pass* pass, const std::map<std::string, Bound>& bound) {
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) continue;
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element) {
        const std::string name = (bind.BindCount > 1) ? std::format("{}[{}]", bind.Name, element) : std::string(bind.Name);
        const auto found = bound.find(name);
        const auto in_list = list_bound.find(name);
        const Bound view_of = (found != bound.end()) ? found->second : ((in_list != list_bound.end()) ? in_list->second : Bound{});
        if (bind.Type == D3D_SIT_CBUFFER) {
          ID3D12ShaderReflectionConstantBuffer* cbuffer = pass->reflection->GetConstantBufferByName(bind.Name);
          D3D12_SHADER_BUFFER_DESC cbuffer_desc = {};
          cbuffer->GetDesc(&cbuffer_desc);
          const UINT size = (cbuffer_desc.Size + 255u) & ~255u;
          ComPtr<ID3D12Resource>& constants = pass->constants[bind.Name];
          if (!constants) {
            constants = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
            constants->Map(0, nullptr, reinterpret_cast<void**>(&pass->mapped[bind.Name]));
            std::memset(pass->mapped[bind.Name], 0, size);
          }
          const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = constants->GetGPUVirtualAddress(), .SizeInBytes = size};
          device->CreateConstantBufferView(&view, handle);
        } else if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
          ID3D12Resource* tlas = (bind.BindPoint == last_scene_register && last_scene_tlas != nullptr ? last_scene_tlas : scene_tlas);
          if (smoke_tlas != nullptr && name == "smoke_scene") tlas = smoke_tlas;
          const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
                                                        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                        .RaytracingAccelerationStructure = {.Location = tlas->GetGPUVirtualAddress()}};
          device->CreateShaderResourceView(nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWSTRUCTURED) {
          const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                         .Buffer = {.NumElements = view_of.elements, .StructureByteStride = std::max(view_of.stride, 4u)}};
          device->CreateUnorderedAccessView(view_of.resource, nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
          const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                         .Buffer = {.NumElements = view_of.elements, .Flags = D3D12_BUFFER_UAV_FLAG_RAW}};
          device->CreateUnorderedAccessView(view_of.resource, nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWTYPED) {
          const DXGI_FORMAT format = (view_of.format != DXGI_FORMAT_UNKNOWN) ? view_of.format : DXGI_FORMAT_R32_UINT;
          D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = view_of.mip}};
          if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.Buffer = {};
            view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
            view.Buffer.NumElements = view_of.elements;
          }
          device->CreateUnorderedAccessView(view_of.resource, nullptr, &view, handle);
        } else {
          const DXGI_FORMAT format = (view_of.format != DXGI_FORMAT_UNKNOWN) ? view_of.format : DXGI_FORMAT_R32G32B32A32_FLOAT;
          D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = view_of.mips}};
          if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = view_of.elements};
            if (bind.Type == D3D_SIT_STRUCTURED) {
              view.Format = DXGI_FORMAT_UNKNOWN;
              view.Buffer.StructureByteStride = std::max(view_of.stride, 4u);
            } else if (bind.Type == D3D_SIT_BYTEADDRESS) {
              view.Format = DXGI_FORMAT_R32_TYPELESS;
              view.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
            } else if (format == DXGI_FORMAT_R32G32B32A32_FLOAT) {
              view.Format = DXGI_FORMAT_R32G32B32A32_UINT;
            }
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray = {.MipLevels = 1, .ArraySize = (view_of.resource != nullptr) ? view_of.resource->GetDesc().DepthOrArraySize : 1u};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            view.TextureCube = {.MipLevels = 1};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
            view.TextureCubeArray = {.MipLevels = 1, .NumCubes = 1};
          }
          device->CreateShaderResourceView(view_of.resource, &view, handle);
        }
        handle.ptr += step;
      }
    }
  };
  // A cbuffer variable by name (an array's element `offset` bytes in); a cbuffer the pass does not read is left out, a
  // variable a read cbuffer does not have ends the test.
  const auto set_bytes = [](Pass* pass, const char* cbuffer, const char* name, const void* value, size_t size, size_t offset = 0) {
    if (!pass->mapped.contains(cbuffer)) return;
    ID3D12ShaderReflectionConstantBuffer* buffer_reflection = pass->reflection->GetConstantBufferByName(cbuffer);
    D3D12_SHADER_VARIABLE_DESC variable = {};
    if (FAILED(buffer_reflection->GetVariableByName(name)->GetDesc(&variable))) {
      std::printf("FAIL: no %s.%s in the pass\n", cbuffer, name);
      std::exit(1);
    }
    std::memcpy(pass->mapped[cbuffer] + variable.StartOffset + offset, value, std::min<size_t>(size, variable.Size - offset));
  };
  // Whether the pass's `cbuffer` has `name` (a build without PATH_DI has no settings block, an older repository another b2).
  const auto has = [](const Pass& pass, const char* cbuffer, const char* name) {
    D3D12_SHADER_VARIABLE_DESC variable = {};
    return pass.mapped.contains(cbuffer) && SUCCEEDED(pass.reflection->GetConstantBufferByName(cbuffer)->GetVariableByName(name)->GetDesc(&variable));
  };
  const auto set_uint = [&](Pass* pass, const char* cbuffer, const char* name, uint32_t value) { set_bytes(pass, cbuffer, name, &value, 4); };
  const auto dispatch = [&](Pass* pass, UINT groups_x = WIDTH / 8, UINT groups_y = HEIGHT / 8) {
    ID3D12DescriptorHeap* heaps[] = {pass->heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(pass->root.Get());
    list->SetPipelineState(pass->pipeline.Get());
    list->SetComputeRootDescriptorTable(0, pass->heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch(groups_x, groups_y, 1);
    return execute();
  };

  // Each pass with the defines build.ps1's list ($di_builds) gives it.
  const std::string build_script = text_of(helper + "build.ps1");
  std::array<Shader, 4> shipped;
  const std::array<std::string, 4> names = {"rt_di_initial", "rt_di_temporal", "rt_di_spatial", "rt_di_shade"};
  for (size_t pass = 0; pass < shipped.size(); ++pass) {
    const std::string entry = std::format("@('{}', '", names[pass]);
    const size_t at = build_script.find(entry);
    CHECK(at != std::string::npos);
    const size_t from = at + entry.size();
    std::wstring defines(build_script.begin() + static_cast<ptrdiff_t>(from), build_script.begin() + static_cast<ptrdiff_t>(build_script.find('\'', from)));
    shipped[pass] = {.file = std::wstring(names[pass].begin(), names[pass].end()) + L".hlsl", .defines = {}};
    for (size_t end = defines.find(L' '); !defines.empty(); end = defines.find(L' ')) {
      shipped[pass].defines.push_back(defines.substr(0, end));
      defines.erase(0, (end == std::wstring::npos) ? end : end + 1);
    }
  }
  std::array<Pass, 4> passes;
  for (size_t pass = 0; pass < passes.size(); ++pass) {
    CHECK(make_pass(shipped[pass], &passes[pass]));
    std::string defines;
    for (const std::wstring& define : shipped[pass].defines) defines += " " + std::string(define.begin(), define.end());
    std::printf("compiled: %s (PATH_REGIR%s)\n", names[pass].c_str(), defines.c_str());
  }
  {
    // A pass's rays by the register of the scene they ask: this trace's (t0), the last trace's, any other.
    const auto rays_by_scene = [](const std::string& disassembly) {
      constexpr std::string_view TRACE = "call void @dx.op.rayQuery_TraceRayInline(i32 179, i32 ";
      std::array<uint32_t, 3> rays = {};
      for (size_t at = disassembly.find(TRACE); at != std::string::npos; at = disassembly.find(TRACE, at + 1)) {
        // Its second operand is the scene's handle, made in a line of its own: "%h = call ... createHandle(i32 57, i8 0, i32
        // <range>, i32 <register>, ...".
        constexpr std::string_view HANDLE = ", %dx.types.Handle ";
        const size_t handle = disassembly.find(HANDLE, at) + HANDLE.size();
        const std::string made = "\n  " + disassembly.substr(handle, disassembly.find(',', handle) - handle) + " = call %dx.types.Handle @dx.op.createHandle(i32 57, i8 0, i32 ";
        const size_t line = disassembly.find(made);
        const size_t range_end = (line == std::string::npos ? line : disassembly.find(", i32 ", line + made.size()));
        const unsigned long scene_register = (range_end == std::string::npos ? ~0ul : std::strtoul(disassembly.c_str() + range_end + 6, nullptr, 10));
        ++rays[scene_register == 0 ? 0 : (scene_register == LAST_SCENE_REGISTER ? 1 : 2)];
      }
      return rays;
    };
    // In each scene one conservative ray (DI_CONSERVATIVE: DiVisible's solid query alone) and the sun's
    // (SunSeenConservative).
    constexpr std::array<uint32_t, 3> BIAS_RAY = {2, 2, 0};
    const std::array<uint32_t, 3> temporal = rays_by_scene(passes[1].disassembly);
    uint32_t others = 0;  // the other passes' rays not in this trace's scene
    for (const size_t pass : {0, 2, 3}) {
      const std::array<uint32_t, 3> rays = rays_by_scene(passes[pass].disassembly);
      // The shading's three rays at the last scene's register are the smoke's (SMOKE_READ): the sun's, the torch's (TorchSmokeLeft) and the sky's (StoreSky).
      others += ((pass == 3) ? ((rays[1] == 3) ? 0 : 1) : rays[1]) + rays[2] + (rays[0] == 0 ? 1 : 0);
    }
    const bool part0 = temporal == BIAS_RAY && others == 0;
    std::printf("%s 0 temporal bias ray built: rt_di_temporal's rays %u in this trace's scene, %u in the last's, %u elsewhere (2, 2, 0: "
                "the conservative rays); the other passes' outside this trace's scene %u (must be 0)\n",
                part0 ? "PASS" : "FAIL", temporal[0], temporal[1], temporal[2], others);
    failures += part0 ? 0 : 1;
  }

  // Every light at one place, 2 m over the floor's middle (each the same target at a pixel), white, smooth, reach 20 m.
  std::array<std::array<float, 4>, 128> lights = {};
  std::array<std::array<float, 4>, 128> colours = {};
  for (uint32_t light = 0; light < LIGHTS; ++light) {
    lights[light] = {1.6f, 2.f, 0.9f, 20.f};
    colours[light] = {1.f, 1.f, 1.f, 1.f};
  }
  std::array<uint32_t, 32> previous = {};
  std::fill(previous.begin(), previous.end(), 0xFFFFFFFFu);
  std::array<uint32_t, 32> kinds = {};  // a byte a light: every one smooth
  uint32_t light_total = LIGHTS;
  uint32_t page_count = ARRAYS;
  uint32_t last_array = 0;
  const auto arrays = [&] { return twattila::dlaa_helper::DiPages{.held = page_count, .last_output = last_array}.Indices(); };
  twattila::dlaa_helper::TorchQuality torch_quality = twattila::dlaa_helper::TorchQuality::OWN;
  float light_size = 0.1f;
  // The torches' list of this trace: `whole` (written by write_whole), or empty: b4's lights with light_previous' places in the last.
  std::vector<ListedTorch> whole;
  bool lights_all = true;  // with `whole`: LIGHTS_ALL, else the tiles' lists bound the torches
  uint32_t listed_first = 0;
  uint32_t listed_last = 0;
  const auto list_of_b4 = [&] {
    std::vector<ListedTorch> torches(lights.size());
    for (uint32_t light = 0; light < torches.size(); ++light) {
      torches[light] = {.place = {lights[light][0], lights[light][1], lights[light][2]},
                        .reach = lights[light][3],
                        .colour = {colours[light][0], colours[light][1], colours[light][2]},
                        .kind = (kinds[light >> 2] >> ((light & 3) * 8)) & 0xFFu};
    }
    return torches;
  };
  // This trace's half and both maps; `last_place`: each torch's number in the last trace's list.
  const auto write_list = [&](std::span<const ListedTorch> torches, std::span<const uint32_t> last_place) {
    std::ranges::copy(torches, list_written + listed_first);
    std::fill_n(maps_written, LISTED_ROOM * 2, NO_TORCH);
    for (uint32_t torch = 0; torch < last_place.size(); ++torch) {
      maps_written[torch] = last_place[torch];
      if (last_place[torch] != NO_TORCH) maps_written[LISTED_ROOM + last_place[torch]] = torch;
    }
  };
  // The camera over the floor, the last trace's too: the picture across is x, down is z, the view is down.
  const float across = camera[1] / camera[0];
  const float down = camera[1] / camera[2];
  const std::array<float, 16> FLOOR_ROWS = {across, 0.f, 0.f, -camera[1], 0.f, 0.f, -down, camera[1], 0.f, 0.f, 0.f, 0.f, 0.f, -1.f, 0.f, camera[1]};
  // The constants a pass reads (set_bytes leaves out a cbuffer it does not).
  const auto set_constants = [&](Pass* pass, uint32_t frame, uint32_t di_flags, uint32_t flags) {
    set_uint(pass, "Settings", "frame", frame);
    set_uint(pass, "Settings", "flags", flags);
    set_uint(pass, "Settings", "width", WIDTH);
    set_uint(pass, "Settings", "height", HEIGHT);
    set_bytes(pass, "Settings", "light_size", &light_size, 4);
    set_uint(pass, "Settings", "light_tile_row", HEIGHT);
    set_bytes(pass, "Paths", "view_projection", FLOOR_ROWS.data(), sizeof(FLOOR_ROWS));
    set_bytes(pass, "Paths", "previous_view_projection", FLOOR_ROWS.data(), sizeof(FLOOR_ROWS));
    set_bytes(pass, "Lights", "lights", lights.data(), sizeof(lights));
    set_uint(pass, "Lights", "light_count", light_total);
    set_bytes(pass, "Lights", "light_colours", colours.data(), sizeof(colours));
    set_bytes(pass, "Lights", "light_previous", previous.data(), sizeof(previous));
    set_bytes(pass, "Lights", "light_kinds", kinds.data(), sizeof(kinds));
    if (whole.empty()) {
      std::vector<uint32_t> last_place(light_total);
      for (uint32_t light = 0; light < light_total; ++light) {
        const uint32_t byte = (previous[light >> 2] >> ((light & 3) * 8)) & 0xFFu;
        last_place[light] = (byte == 255) ? NO_TORCH : byte;
      }
      write_list(list_of_b4(), last_place);
    }
    // b4's listed_lights, listed_first and listed_lights_last by their place: another repository's b4 may not name them.
    const std::array<uint32_t, 3> listed_words = {whole.empty() ? light_total : static_cast<uint32_t>(whole.size()), listed_first, listed_last};
    if (pass->mapped.contains("Lights")) std::memcpy(pass->mapped["Lights"] + sizeof(lights) + sizeof(light_total), listed_words.data(), sizeof(listed_words));
    set_uint(pass, "DiPass", "di_block_row_pitch", layout.reservoirBlockRowPitch);
    set_uint(pass, "DiPass", "di_array_pitch", layout.reservoirArrayPitch);
    set_uint(pass, "DiPass", "di_flags", di_flags | twattila::dlaa_helper::DiHistoryFlags(twattila::dlaa_helper::HISTORY_R));
    if (has(*pass, "DiPass", "di_uniform_random")) set_uint(pass, "DiPass", "di_uniform_random", frame * 2654435761u);
    if (has(*pass, "Lights", "di_settings")) {
      using namespace twattila::dlaa_helper;
      const RTXDI_Parameters settings = MakeDiParameters(TorchPreset(torch_quality, lights_all && !whole.empty()), HISTORY_R, di_flags,
                                                         {.reservoirs = layout, .arrays = arrays(), .permutation_random = frame * 2654435761u});
      set_bytes(pass, "Lights", "di_settings", &settings, sizeof(settings));
    }
    set_uint(pass, "DiPass", "di_offset_mask", OFFSETS - 1);
  };
  // This frame's lights as the last trace's (the list's other half).
  const auto keep_lights = [&] {
    std::ranges::copy(list_of_b4(), list_written + (LISTED_ROOM - listed_first));
    listed_last = static_cast<uint32_t>(lights.size());
  };
  // The DI passes' textures and buffers by name.
  const auto di_bound = [&] {
    return std::map<std::string, Bound>{
        {"positions", {positions_texture.Get()}},
        {"ambient_positions", {last_positions_texture.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
        {"sun", {sun_texture.Get()}},
        {"light_mask", {mask_texture.Get(), DXGI_FORMAT_R32_UINT}},
        {"light_history[0]", {history_textures[0].Get(), DXGI_FORMAT_R32_UINT}},
        {"light_history[1]", {history_textures[1].Get(), DXGI_FORMAT_R32_UINT}},
        {"di_members", {members_texture.Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
        {"light_surface", {surface_texture.Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
        {"light_surface_previous", {previous_surface_texture.Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
        {"di_reservoirs", {reservoirs.Get(), DXGI_FORMAT_UNKNOWN, layout.reservoirArrayPitch * ARRAYS, sizeof(RTXDI_PackedDIReservoir)}},
        {"di_offsets", {offsets.Get(), DXGI_FORMAT_R32G32_FLOAT, OFFSETS}},
        {"di_light[0]", {light_textures[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"di_light[1]", {light_textures[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"pair_diffuse", {pair_textures[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"pair_specular", {pair_textures[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"di_origin[0]", {origin_textures[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
        {"di_origin[1]", {origin_textures[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
    };
  };
  // The tiles' lists to the GPU, and `targets` bound and with their constants.
  const auto prepare = [&](std::span<Pass> targets, bool members_off, uint32_t frame, uint32_t di_flags) {
    std::vector<uint32_t> mask;
    std::vector<std::array<uint32_t, 4>> members;
    mask_and_members(members_off, &mask, &members);
    fill(mask_texture.Get(), mask.data(), 4);
    fill(members_texture.Get(), members.data(), 16);
    if (!execute()) return false;
    staging.clear();  // the uploads copied (41 MB a run at 4K)
    const std::map<std::string, Bound> bound = di_bound();
    for (Pass& pass : targets) {
      bind_pass(&pass, bound);
      set_constants(&pass, frame, di_flags, RECONSTRUCTED);
    }
    return true;
  };
  // The four passes in order: the reservoirs after the first (`initial`) and the third (`shaded`), and the two lights.
  const auto run = [&](bool members_off, uint32_t frame, uint32_t di_flags, std::vector<RTXDI_PackedDIReservoir>* initial,
                       std::vector<RTXDI_PackedDIReservoir>* shaded, std::vector<uint8_t>* slm, std::vector<uint8_t>* skin) {
    if (!prepare(passes, members_off, frame, di_flags)) return false;
    for (size_t pass = 0; pass < passes.size(); ++pass) {
      if (!dispatch(&passes[pass])) return false;
      if (pass == 0) {
        const std::vector<uint8_t> bytes = read_buffer(reservoirs.Get(), arrays().initialSamplingOutputBufferIndex * array_bytes, array_bytes);
        initial->resize(layout.reservoirArrayPitch);
        std::memcpy(initial->data(), bytes.data(), array_bytes);
      }
    }
    const std::vector<uint8_t> bytes = read_buffer(reservoirs.Get(), arrays().shadingInputBufferIndex * array_bytes, array_bytes);
    shaded->resize(layout.reservoirArrayPitch);
    std::memcpy(shaded->data(), bytes.data(), array_bytes);
    *slm = read_texture(light_textures[0].Get(), 8);
    *skin = read_texture(light_textures[1].Get(), 8);
    return true;
  };
  // RTXDI's block-linear place of a pixel (ReservoirAddressing.hlsli).
  const auto place = [&](uint32_t x, uint32_t y) {
    return (y / 16) * layout.reservoirBlockRowPitch + (x / 16) * 256 + (y % 16) * 16 + (x % 16);
  };
  // Parts 1-2's lists as 128-bit sets (a find over a list a pixel, 2 x 16 x 8.3M times, was the CPU's time).
  std::vector<std::array<uint32_t, 4>> listed_bits(tile_lists.size(), {0u, 0u, 0u, 0u});
  for (size_t tile = 0; tile < tile_lists.size(); ++tile) {
    for (const uint32_t light : tile_lists[tile]) listed_bits[tile][light >> 5] |= 1u << (light & 31);
  }
  const auto listed = [&](uint32_t x, uint32_t y, uint32_t light) {
    return light < 128 && (listed_bits[(y / TILE) * TILES_X + (x / TILE)][light >> 5] & (1u << (light & 31))) != 0;
  };
  const auto half = [](const std::vector<uint8_t>& texels, size_t index) {
    uint16_t value;
    std::memcpy(&value, texels.data() + index * 2, 2);
    return static_cast<double>(DirectX::PackedVector::XMConvertHalfToFloat(value));
  };

  using Float4 = std::array<float, 4>;
  const auto default_buffer = [&](const void* data, size_t size) {
    ComPtr<ID3D12Resource> resource = buffer(size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    if (data != nullptr) {
      const ComPtr<ID3D12Resource> source = upload(data, size);
      list->CopyBufferRegion(resource.Get(), 0, source.Get(), 0, size);
      if (!execute()) resource.Reset();
    }
    return resource;
  };
  const auto with_mutant = [](Shader shader, const wchar_t* file, const char* from, const char* to) {
    shader.mutant = {file, from, to};
    return shader;
  };
  constexpr const wchar_t* BRIDGE = L"rt_rtxdi_bridge.hlsli";
  // The least matte colour of the pick's target (parts 41 and 43), and where the game's light reads its surface, there raised in the shading too.
  constexpr const char* LEAST = "? (uint)ceil(255.f * saturate(sqrt(0.2f / (1.f - (float)(surface.texel.y >> 24u) / 255.f)))) : 51u;";
  constexpr const char* LIT_SURFACE = "  surface.channel_3 = float4(texel.z & 0xFFu,";
  constexpr const char* LIT_SURFACE_RAISED =
      "  surface.channel_2.rgb = max(surface.channel_2.rgb, ((texel.w & 0xFFu) == TW_POINT_LIGHT_SLM) ? 115.f / 255.f : 0.2f);\n  surface.channel_3 = float4(texel.z & 0xFFu,";

  std::array<char, 8> only_text = {};
  GetEnvironmentVariableA("TW_RT_DI_ONLY", only_text.data(), static_cast<DWORD>(only_text.size()));
  const std::string_view only = only_text.data();
  // 43. The matte colour counts as 0.2 or more in the pick's target alone (RAB_GetLightSampleTargetPdfForSurface).
  if (only.empty() || only == "43" || only == "rest") {
    using namespace twattila::dlaa_helper;
    constexpr uint32_t RUN = 32;
    constexpr uint32_t PARITY = 32768;  // rt_camera.hlsli PATH_AMBIENT_PARITY
    constexpr uint32_t SQUARE = 8;
    constexpr uint32_t SKIN_ROWS = HEIGHT / 2;  // from here skin, over it slm
    constexpr uint32_t BARE_ROWS = 32;          // the reuse's radius: so many on each side hold nothing, or slm and skin would weigh each other
    constexpr float CONE = 0.02f;
    constexpr double WEIGHT_BAR = 0.01;  // the targets of two pixels 32 apart (2.7 cm) differ by their place alone
    constexpr uint32_t GAME_SKY = 262144 | 1073741824;  // rt_sky.hlsli PATH_AMBIENT, PATH_KEEP_CUBE
    constexpr float SKY_RANGE = 1.0e4f;
    // The camera of `positions`, 6 m up and looking down, its near plane 0.5 m: the sun's rays leave a surface by its pixel's size.
    constexpr std::array<Float4, 4> LOOKING_DOWN = {{{3.75f, 0.f, 0.f, -6.f}, {0.f, 0.f, -20.f / 3.f, 6.f}, {0.f, -1.f, 0.f, 5.5f}, {0.f, -1.f, 0.f, 6.f}}};
    const auto bare = [](uint32_t y) { return y + BARE_ROWS >= SKIN_ROWS && y < SKIN_ROWS + BARE_ROWS; };
    std::vector<std::array<float, 4>> places = positions;
    std::vector<std::array<uint32_t, 4>> squares = surface;
    std::vector<std::array<uint32_t, 4>> over = surface;  // just over the least colour: there the real one counts
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        if (bare(y)) places[(size_t{y} * WIDTH) + x] = {};
        const bool light_one = ((x / SQUARE) + (y / SQUARE)) % 2 == 1;
        const bool skin = y >= SKIN_ROWS;
        const uint32_t base = skin ? (light_one ? 45u : 25u) : (light_one ? 100u : 40u);
        std::array<uint32_t, 4>& texel = squares[(size_t{y} * WIDTH) + x];
        texel[1] = ((skin ? 10u : (light_one ? 128u : 77u)) << 24) | base | (base << 8) | (base << 16);
        texel[3] = skin ? 3u : 1u;
        const uint32_t bright = skin ? (light_one ? 90u : 54u) : (light_one ? 160u : 120u);
        over[(size_t{y} * WIDTH) + x] = {texel[0], (10u << 24) | bright | (bright << 8) | (bright << 16), texel[2], texel[3]};
      }
    }
    std::vector<std::array<float, 4>> sunny = sun;
    const float length = std::sqrt(0.36f + 1.f + 0.04f);
    sunny[0] = {0.6f / length, 1.f / length, 0.2f / length, 1.f};
    sunny[2] = {2.f * 0.004f, 1.8f * 0.004f, 1.5f * 0.004f, 0.004f};
    std::vector<std::array<float, 4>> overcast = sun;  // no sun, the game's cube alike on its six sides (its scale, Attila's form: as part 41's)
    for (size_t side = 3; side < 9; ++side) overcast[side] = {0.4f, 0.4f, 0.4f, 0.f};
    overcast[3][3] = 1.f;
    overcast[4][3] = 1.44f;
    overcast[6][3] = 1.f;
    const auto kept_lists = tile_lists;
    light_size = 0.f;
    const ComPtr<ID3D12Resource> share = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
    const ComPtr<ID3D12Resource> seen = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
    const ComPtr<ID3D12Resource> sky = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const std::array<ComPtr<ID3D12Resource>, 2> starts = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT)};
    fill(positions_texture.Get(), places.data(), 16);
    fill(last_positions_texture.Get(), places.data(), 16);
    CHECK(execute());
    // The floor's body 1 m under its pixels: their normal in 8 bits (128, 255, 128) leans 0.32 degrees, and 8 in a million rays drawn round it would go into
    // a floor that lies at the pixels.
    const std::vector<std::array<float, 3>> deeper = {{-100.f, -1.f, -100.f}, {100.f, -1.f, -100.f}, {100.f, -1.f, 100.f},
                                                      {-100.f, -1.f, -100.f}, {100.f, -1.f, 100.f}, {-100.f, -1.f, 100.f}};
    Scene deep_floor;
    CHECK(make_scene(deeper, &deep_floor));
    scene_tlas = deep_floor.tlas.Get();

    enum Area : size_t { SLM, SKIN, AREAS };
    enum class Lit : uint32_t { TORCH, SUN, SKY };
    struct Found {
      std::array<uint32_t, AREAS> uneven = {};    // pixels whose weight is off 1 by over the bar, or without a light
      std::array<uint32_t, AREAS> miscoloured = {};  // whose light is not the weight times the light on their real colour
      std::array<double, AREAS> worst = {1.0, 1.0};  // the weight furthest off 1
      std::array<double, AREAS> noise = {};       // the weights' deviation
      std::array<double, AREAS> most = {1.0, 1.0};   // the shown light over the right one, furthest off
    };
    const auto measure = [&](Lit lit, bool above, const std::array<Shader, 4>& shaders, Found* found) {
      const uint32_t torches = (lit == Lit::TORCH) ? 1u : 0u;
      for (auto& tile_list : tile_lists) tile_list.assign(torches, 0u);
      std::vector<uint32_t> mask;
      std::vector<std::array<uint32_t, 4>> members;
      mask_and_members(false, &mask, &members);
      fill(mask_texture.Get(), mask.data(), 4);
      fill(members_texture.Get(), members.data(), 16);
      fill(surface_texture.Get(), (above ? over : squares).data(), 16);
      fill(previous_surface_texture.Get(), (above ? over : squares).data(), 16);
      fill(sun_texture.Get(), ((lit == Lit::SKY) ? overcast : sunny).data(), 16);
      if (!execute()) return false;
      staging.clear();
      const ComPtr<ID3D12Resource> output = default_buffer(nullptr, size_t{WIDTH} * HEIGHT * sizeof(Float4));
      const std::array<Float4, 4> no_sun = {};
      const ComPtr<ID3D12Resource> last_sun = default_buffer(no_sun.data(), sizeof(no_sun));
      std::map<std::string, Bound> bound = di_bound();
      bound["sun_share"] = {share.Get(), DXGI_FORMAT_R16G16_FLOAT};
      bound["visibility"] = {seen.Get(), DXGI_FORMAT_R8_UNORM};
      bound["di_sky"] = {sky.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_sun_origin[0]"] = {starts[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_sun_origin[1]"] = {starts[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_last_sun"] = {last_sun.Get(), DXGI_FORMAT_UNKNOWN, 4, sizeof(Float4)};
      bound["probe_out"] = {output.Get(), DXGI_FORMAT_UNKNOWN, WIDTH * HEIGHT, sizeof(Float4)};
      const Shader reads = {.file = L"..\\..\\..\\..\\test\\tw_rt_di\\di_probe.hlsl", .defines = {L"PATH_DI", L"PROBE_LEAST"}};
      std::array<Pass, 5> steps;
      for (size_t step = 0; step < steps.size(); ++step) {
        if (!make_pass((step < shaders.size()) ? shaders[step] : reads, &steps[step])) return false;
        bind_pass(&steps[step], bound);
      }
      light_total = torches;
      listed_last = torches;
      if (lit == Lit::TORCH) {
        // So far aside that its highlight lies out of view: the game's shine changes by more than the bar over 32 pixels.
        whole = {{.place = {-5.f, 6.f, 0.5f}, .reach = 60.f, .colour = {100.f, 100.f, 100.f}, .kind = 0u}};
        constexpr std::array<uint32_t, 1> SAME_PLACE = {0u};
        for (const uint32_t first : {LISTED_ROOM, 0u}) {
          listed_first = first;
          write_list(whole, SAME_PLACE);
        }
      }
      DiPreset preset = TORCHES_ONLY;
      if (lit == Lit::SUN) {
        preset = WithoutSky(FULLSAMPLE_ULTRA);
      } else if (lit == Lit::SKY) {
        preset = SurfaceRayAlone(FULLSAMPLE_ULTRA);
      }
      const uint32_t memory = ((lit == Lit::TORCH) ? 0u : DI_SUN) | ((lit == Lit::SKY) ? DI_SKY : 0u);
      const uint32_t memory_before = DI_HISTORY | ((lit == Lit::SKY) ? DI_SKY_LAST : 0u);
      bool ran = true;
      for (uint32_t frame = 1; ran && frame <= RUN; ++frame) {
        const RTXDI_Parameters settings = MakeDiParameters(preset, HISTORY_R, 0, {.reservoirs = layout, .arrays = arrays(), .permutation_random = frame * 2654435761u});
        for (size_t step = 0; ran && step < steps.size(); ++step) {
          if (step + 1 == steps.size() && frame < RUN) break;
          set_constants(&steps[step], frame, ((frame == 1) ? 0u : memory_before) | memory, RECONSTRUCTED);
          set_bytes(&steps[step], "Lights", "di_settings", &settings, sizeof(settings));
          set_bytes(&steps[step], "Settings", "sun_cone", &CONE, sizeof(CONE));
          set_uint(&steps[step], "Paths", "path_flags", GAME_SKY | ((frame % 2 == 0) ? PARITY : 0u));
          set_bytes(&steps[step], "Paths", "sky_range", &SKY_RANGE, sizeof(SKY_RANGE));
          set_bytes(&steps[step], "Paths", "view_projection", LOOKING_DOWN.data(), sizeof(LOOKING_DOWN));
          set_bytes(&steps[step], "Paths", "previous_view_projection", LOOKING_DOWN.data(), sizeof(LOOKING_DOWN));
          ran = dispatch(&steps[step]);
        }
        last_array = arrays().shadingInputBufferIndex;
      }
      last_array = 0;
      light_total = LIGHTS;
      listed_last = 0;
      whole.clear();
      if (!ran) return false;
      const std::vector<uint8_t> bytes = read_buffer(output.Get(), 0, size_t{WIDTH} * HEIGHT * sizeof(Float4));
      std::array<double, AREAS> sum = {};
      std::array<double, AREAS> sum_squared = {};
      for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
        if (bare(static_cast<uint32_t>(pixel / WIDTH))) continue;
        Float4 value;
        std::memcpy(&value, bytes.data() + (pixel * sizeof(value)), sizeof(value));
        const auto [weight, shown, on_real_colour, kept] = value;
        const Area area = (pixel >= size_t{SKIN_ROWS} * WIDTH) ? SKIN : SLM;
        sum[area] += weight;
        sum_squared[area] += double{weight} * weight;
        if (std::abs(weight - 1.0) > std::abs(found->worst[area] - 1.0)) found->worst[area] = weight;
        if (!(kept == 1.f && std::abs(weight - 1.0) <= WEIGHT_BAR)) ++found->uneven[area];
        const double right = double{weight} * on_real_colour;
        const double over = shown / right;
        if (std::abs(over - 1.0) > std::abs(found->most[area] - 1.0)) found->most[area] = over;
        // One step of a half float, the format of the light and of K.
        if (!(right > 0.0 && std::abs(shown - right) <= std::exp2(std::floor(std::log2(std::max(right, std::exp2(-14.0)))) - 10.0))) ++found->miscoloured[area];
      }
      constexpr double COUNT = double{WIDTH} * (SKIN_ROWS - BARE_ROWS);
      for (size_t area = 0; area < AREAS; ++area) found->noise[area] = std::sqrt(std::max((sum_squared[area] / COUNT) - ((sum[area] / COUNT) * (sum[area] / COUNT)), 0.0));
      return true;
    };
    // The bars an area is off: "weight", "colour", both or none.
    enum Bar : uint32_t { NONE = 0, WEIGHT = 1, COLOUR = 2 };
    struct Case {
      const char* name;
      Lit lit;
      std::array<uint32_t, AREAS> off;  // the bars that must be off
      const wchar_t* file = nullptr;
      const char* from = nullptr;
      const char* to = nullptr;
      bool above = false;  // the squares over the least colour
    };
    constexpr const char* FLOOR = "  surface.texel.y = max(surface.texel.y & 0xFFu, least)";
    constexpr const char* NOT_THE_SUN = "  if (light_sample.light != SUN_LIGHT) surface.texel.y = max(surface.texel.y & 0xFFu, least)";
    constexpr const char* NOT_THE_SKY = "  if (light_sample.light != SKY_LIGHT) surface.texel.y = max(surface.texel.y & 0xFFu, least)";
    constexpr std::array<Case, 13> CASES = {{
        {"a torch", Lit::TORCH, {NONE, NONE}},
        {"the sun", Lit::SUN, {NONE, NONE}},
        {"the sky", Lit::SKY, {NONE, NONE}},
        {"squares over the least colour, a torch", Lit::TORCH, {WEIGHT, WEIGHT}, nullptr, nullptr, nullptr, true},
        {"mutant, the colour as it is, a torch", Lit::TORCH, {WEIGHT, WEIGHT}, BRIDGE, LEAST, "? 0u : 0u;"},
        {"mutant, the colour as it is, the sun", Lit::SUN, {WEIGHT, WEIGHT}, BRIDGE, LEAST, "? 0u : 0u;"},
        {"mutant, the sun by its real colour, a torch", Lit::TORCH, {NONE, NONE}, BRIDGE, FLOOR, NOT_THE_SUN},
        {"mutant, the sun by its real colour, the sun", Lit::SUN, {WEIGHT, WEIGHT}, BRIDGE, FLOOR, NOT_THE_SUN},
        {"mutant, the sky by its real colour, the sky", Lit::SKY, {WEIGHT, WEIGHT}, BRIDGE, FLOOR, NOT_THE_SKY},
        {"mutant, slm's least not for a squared colour, a torch", Lit::TORCH, {WEIGHT, NONE}, BRIDGE, LEAST, "? 51u : 51u;"},
        {"mutant, slm's least before its reflectance, a torch", Lit::TORCH, {WEIGHT, NONE}, BRIDGE, LEAST, "? 115u : 51u;"},
        {"mutant, the least colour twice as high, squares over 0.2, a torch", Lit::TORCH, {NONE, NONE}, BRIDGE, LEAST, "? 163u : 102u;", true},
        {"mutant, the least colour in the shading too, a torch", Lit::TORCH, {COLOUR, COLOUR}, L"rt_di_surface.hlsli", LIT_SURFACE, LIT_SURFACE_RAISED},
    }};
    for (const Case& row : CASES) {
      std::array<Shader, 4> shaders = shipped;
      if (row.file != nullptr) {
        for (Shader& shader : shaders) shader = with_mutant(shader, row.file, row.from, row.to);
      }
      Found now;
      CHECK(measure(row.lit, row.above, shaders, &now));
      bool passed = true;
      std::string said;
      for (size_t area = 0; area < AREAS; ++area) {
        const uint32_t off = ((now.uneven[area] != 0) ? WEIGHT : NONE) | ((now.miscoloured[area] != 0) ? COLOUR : NONE);
        passed = passed && off == row.off[area];
        said += std::format("; {}: {} weights off 1 by over 0.01 (the furthest {:.4f}, noise {:.4f}), {} lights not the weight x the light on the real colour (the furthest {:.4f} of it)",
                            (area == SLM) ? "slm" : "skin", now.uneven[area], now.worst[area], now.noise[area], now.miscoloured[area], now.most[area]);
      }
      std::printf("%s 43 %s%s\n", passed ? "PASS" : "FAIL", row.name, said.c_str());
      failures += passed ? 0 : 1;
    }
    tile_lists = kept_lists;
    light_size = 0.1f;
    listed_first = 0;
    fill(positions_texture.Get(), positions.data(), 16);
    fill(last_positions_texture.Get(), last_positions.data(), 16);
    fill(surface_texture.Get(), surface.data(), 16);
    fill(previous_surface_texture.Get(), surface.data(), 16);
    fill(sun_texture.Get(), sun.data(), 16);
    scene_tlas = floor_scene.tlas.Get();
    CHECK(execute());
  }
  if (only == "43") {
    std::printf(failures == 0 ? "ALL PASSED (parts 0 and 43 alone)\n" : "FAILED (parts 0 and 43 alone)\n");
    return failures == 0 ? 0 : 1;
  }

  constexpr uint32_t LIGHT_VALID = 0x80000000u;
  // A last trace's reservoirs into every array (the temporal pass reads DI_HISTORY_ARRAY's), copied before the upload buffer
  // goes.
  const auto load_history = [&](const std::vector<RTXDI_PackedDIReservoir>& history) {
    ComPtr<ID3D12Resource> history_upload = upload(history.data(), history.size() * sizeof(RTXDI_PackedDIReservoir));
    std::array<D3D12_RESOURCE_BARRIER, 2> states = {};
    for (size_t at = 0; at < states.size(); ++at) {
      states[at] = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                    .Transition = {.pResource = reservoirs.Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                   .StateBefore = (at == 0) ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_COPY_DEST,
                                   .StateAfter = (at == 0) ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_UNORDERED_ACCESS}};
    }
    list->ResourceBarrier(1, &states[0]);
    list->CopyBufferRegion(reservoirs.Get(), 0, history_upload.Get(), 0, history.size() * sizeof(RTXDI_PackedDIReservoir));
    list->ResourceBarrier(1, &states[1]);
    return execute();
  };
  // 45. The final ray's answer. TW_RT_DI_ONLY=45: it and part 0 alone; what it changes goes back.
  if (only.empty() || only == "45" || only == "rest") {
    using twattila::dlaa_helper::DiPreset;
    using twattila::dlaa_helper::TorchQuality;
    constexpr uint32_t ANSWER_FRAME = FRAMES + 45;
    constexpr uint32_t SEEN = 0x3FFFFu;  // three channels of 6 bits
    constexpr size_t PICTURE = size_t{WIDTH} * HEIGHT;
    // A board 1 m up, half way to the lamps, over one half of the floor.
    std::vector<std::array<float, 3>> under_board = triangles;
    under_board.insert(under_board.end(), {{-10.f, 1.f, -10.f}, {1.6f, 1.f, -10.f}, {1.6f, 1.f, 10.f}, {-10.f, 1.f, -10.f}, {1.6f, 1.f, 10.f}, {-10.f, 1.f, 10.f}});
    Scene shade;
    CHECK(make_scene(under_board, &shade));
    scene_tlas = shade.tlas.Get();
    std::vector<RTXDI_PackedDIReservoir> initial, shaded;
    std::vector<uint8_t> slm, skin;
    CHECK(run(false, ANSWER_FRAME, DI_NO_TEMPORAL | DI_NO_SPATIAL, &initial, &shaded, &slm, &skin));  // each pixel's ray origin

    // Reservoirs of every kind: none, weight 0, answers of 0 to 6 frames and up to 20 pixels each way, seen and blocked.
    std::mt19937 draw(3267);
    std::vector<RTXDI_PackedDIReservoir> before(size_t{layout.reservoirArrayPitch} * ARRAYS);
    for (RTXDI_PackedDIReservoir& reservoir : before) {
      const uint32_t kind = draw();
      const uint32_t away = draw();
      const uint32_t across = static_cast<uint32_t>(static_cast<int32_t>(away % 41) - 20) & 0xFFu;
      const uint32_t down = static_cast<uint32_t>(static_cast<int32_t>((away >> 8) % 41) - 20) & 0xFFu;
      reservoir = {.lightData = ((kind & 15) == 0) ? 0u : (LIGHT_VALID | (draw() % LIGHTS)),
                   .uvData = draw(),
                   .mVisibility = ((((kind >> 4) & 1) != 0) ? SEEN : 0u) | ((1 + ((kind >> 5) % 20)) << 18),
                   .distanceAge = across | (down << 8) | (((kind >> 16) % 7) << 16),
                   .targetPdf = 1.f,
                   .weight = ((kind & 15) == 1) ? 0.f : (1.f + static_cast<float>((kind >> 12) & 15))};
    }
    std::array<ComPtr<ID3D12Resource>, 2> luminance = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT)};
    struct Shaded {
      std::array<std::vector<uint8_t>, 3> textures;  // the light, or its two parts and how bright they are
      std::vector<uint8_t> reservoirs;
      bool others_kept = true;  // the pages the shading does not own
    };
    const auto pair_build = [](const Shader& shader) { return std::ranges::find(shader.defines, L"DI_PAIR") != shader.defines.end(); };
    const auto shade_with = [&](const Shader& shader, const DiPreset& preset, bool look_at_others, Shaded* found) {
      std::array<Pass, 1> pass;
      if (!make_pass(shader, &pass[0]) || !load_history(before) || !prepare(pass, false, ANSWER_FRAME, 0)) return false;
      std::map<std::string, Bound> bound = di_bound();
      for (size_t set = 0; set < luminance.size(); ++set) bound[std::format("torch_luminance[{}]", set)] = {luminance[set].Get(), DXGI_FORMAT_R16G16_FLOAT};
      bind_pass(&pass[0], bound);
      const RTXDI_Parameters settings = MakeDiParameters(preset, twattila::dlaa_helper::HISTORY_R, 0, {.reservoirs = layout, .arrays = arrays(), .permutation_random = 0});
      set_bytes(&pass[0], "Lights", "di_settings", &settings, sizeof(settings));
      if (!dispatch(&pass[0])) return false;
      if (pair_build(shader)) {
        found->textures = {read_texture(pair_textures[0].Get(), 8), read_texture(pair_textures[1].Get(), 8), read_texture(luminance[1].Get(), 4)};  // DiParity 1: no path_flags
      } else {
        found->textures[0] = read_texture(light_textures[0].Get(), 8);
      }
      found->reservoirs = read_buffer(reservoirs.Get(), arrays().shadingInputBufferIndex * array_bytes, array_bytes);
      for (uint32_t array = 0; look_at_others && array < ARRAYS; ++array) {
        if (array == arrays().shadingInputBufferIndex) continue;
        const std::vector<uint8_t> after = read_buffer(reservoirs.Get(), array * array_bytes, array_bytes);
        found->others_kept = found->others_kept && std::memcmp(after.data(), &before[size_t{array} * layout.reservoirArrayPitch], array_bytes) == 0;
      }
      return true;
    };

    // Pixels off RTXDI's rule [NV: RTXDI FullSample ShadingHelpers.hlsli:75-100, ShadeSamples.hlsl:63-78; RTXDI-Library Reservoir.hlsli:79-134]
    // written once more here, bit for bit: their light, their reservoir, how bright NRD hears they are. And what the rule met.
    struct Unlike {
      size_t light = 0, reservoirs = 0, brightness = 0, kept = 0, kept_dark = 0, seen = 0, blocked = 0;
      bool others_kept = true;
      [[nodiscard]] bool Right() const { return light == 0 && reservoirs == 0 && brightness == 0 && others_kept; }
    };
    const auto against_the_rule = [&](const Shaded& found, const DiPreset& preset, const Shaded& whole_light, const std::vector<uint8_t>& ray_sees) {
      Unlike unlike = {.others_kept = found.others_kept};
      const size_t first = size_t{arrays().shadingInputBufferIndex} * layout.reservoirArrayPitch;
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const size_t pixel = (size_t{y} * WIDTH) + x;
          RTXDI_PackedDIReservoir reservoir = before[first + place(x, y)];
          bool kept = false;
          bool lit = false;
          if (reservoir.lightData != 0 && reservoir.weight > 0.f) {
            const int32_t across = static_cast<int8_t>(reservoir.distanceAge & 0xFFu);
            const int32_t down = static_cast<int8_t>((reservoir.distanceAge >> 8) & 0xFFu);
            const uint32_t age = reservoir.distanceAge >> 16;
            kept = preset.reuse_final_ray && age > 0 && age <= 4 && (across * across) + (down * down) < 16 * 16;
            lit = kept ? ((reservoir.mVisibility & SEEN) != 0) : (ray_sees[pixel] != 0);
            if (!kept && (preset.reuse_final_ray || preset.drop_blocked_light)) {
              reservoir.mVisibility = (reservoir.mVisibility & ~SEEN) | (lit ? SEEN : 0u);
              reservoir.distanceAge = 0;
              if (preset.drop_blocked_light && !lit) {
                reservoir.lightData = 0;
                reservoir.weight = 0.f;
              }
            }
            ++(kept ? (lit ? unlike.kept : unlike.kept_dark) : (lit ? unlike.seen : unlike.blocked));
          }
          constexpr std::array<uint8_t, 8> DARK = {};
          for (size_t part = 0; part < 2 && !found.textures[part].empty(); ++part) {
            const uint8_t* wanted = lit ? &whole_light.textures[part][pixel * 8] : DARK.data();
            if (std::memcmp(&found.textures[part][pixel * 8], wanted, 8) != 0) {
              ++unlike.light;
              break;
            }
          }
          if (!found.textures[2].empty()) {
            const uint8_t* wanted = (lit && !kept) ? &whole_light.textures[2][pixel * 4] : DARK.data();
            unlike.brightness += (std::memcmp(&found.textures[2][pixel * 4], wanted, 4) != 0) ? 1 : 0;
          }
          unlike.reservoirs += (std::memcmp(&found.reservoirs[place(x, y) * sizeof(reservoir)], &reservoir, sizeof(reservoir)) != 0) ? 1 : 0;
        }
      }
      return unlike;
    };
    const auto told = [](const Unlike& unlike) {
      return std::format("{} lights, {} reservoirs and {} brightnesses off the rule, the other pages {}", unlike.light, unlike.reservoirs, unlike.brightness,
                         unlike.others_kept ? "kept" : "CHANGED");
    };
    const DiPreset standard = TorchPreset(TorchQuality::OWN, false);
    const DiPreset medium = TorchPreset(TorchQuality::MEDIUM, false);
    DiPreset answers_alone = medium;
    answers_alone.skip_fresh_history_ray = answers_alone.drop_blocked_light = false;
    DiPreset thrown_out_alone = medium;
    thrown_out_alone.reuse_final_ray = false;
    struct Arm {
      const char* name;
      DiPreset preset;
    };
    const std::array<Arm, 7> arms = {{{"Medium", medium}, {"Fast", TorchPreset(TorchQuality::FAST, false)}, {"the answers kept alone", answers_alone},
                                      {"blocked light thrown out alone", thrown_out_alone}, {"Standard", standard}, {"Unbiased", TorchPreset(TorchQuality::UNBIASED, false)},
                                      {"Ultra", TorchPreset(TorchQuality::ULTRA, false)}}};
    struct Fault {
      const char* what;
      size_t arm;
      const char* from;
      const char* to;
      bool pair = false;
    };
    constexpr const char* STORED = "RTXDI_StoreDIReservoir(reservoir, DiReservoirParameters(), id.xy, DI_SHADE_ARRAY);";
    constexpr std::array<Fault, 10> FAULTS = {{
        {"blocked light stays in the memory", 0, "arrives, drops);", "arrives, false);"},
        {"its count goes with it", 0, STORED, "reservoir.M = 0; RTXDI_StoreDIReservoir(reservoir, DiReservoirParameters(), id.xy, DI_SHADE_ARRAY);"},
        {"a new answer keeps an age", 0, STORED, "reservoir.age = 1u; RTXDI_StoreDIReservoir(reservoir, DiReservoirParameters(), id.xy, DI_SHADE_ARRAY);"},
        {"an answer of 5 frames taken", 0, "di_settings.shadingParams.finalVisibilityMaxAge;", "di_settings.shadingParams.finalVisibilityMaxAge + 1u;"},
        {"one from 16 pixels off taken", 0, "di_settings.shadingParams.finalVisibilityMaxDistance;", "di_settings.shadingParams.finalVisibilityMaxDistance + 0.01f;"},
        {"stored into the last trace's page", 0, STORED, "RTXDI_StoreDIReservoir(reservoir, DiReservoirParameters(), id.xy, DI_HISTORY_ARRAY);"},
        {"no answer kept", 0, "if (keeps) {", "if (false) {"},
        {"light thrown out by the answers' switch", 2, "di_settings.temporalResamplingParams.enableVisibilityShortcut != 0u;", "keeps;"},
        {"stored by a set that reads none", 4, "if (keeps || drops) {", "if (true) {"},
        {"a kept answer's light told to NRD as today's", 0, "if (kept_answer) {", "if (false) {", true},
    }};
    bool part45 = true;
    for (const Shader& build : {shipped[3], Shader{.file = L"rt_di_shade.hlsl", .defines = {L"PATH_DI", L"DI_PAIR"}}}) {
      const char* const name = pair_build(build) ? "in two parts" : "whole";
      // Every pick's light without its ray, and which of them the ray sees: what this build does without either switch.
      Shaded whole_light;
      Shaded with_ray;
      CHECK(shade_with(with_mutant(build, L"rt_di_shade.hlsl", "(RAB_GetConservativeVisibility(surface, light_sample) ? 1.f : 0.f)", "1.f"), standard, false, &whole_light));
      CHECK(shade_with(build, standard, false, &with_ray));
      std::vector<uint8_t> ray_sees(PICTURE);
      for (size_t pixel = 0; pixel < PICTURE; ++pixel) ray_sees[pixel] = (half(with_ray.textures[0], pixel * 4) > 0.0) ? 1 : 0;
      for (size_t arm = 0; arm < arms.size(); ++arm) {
        Shaded found;
        CHECK(shade_with(build, arms[arm].preset, arm == 0, &found));
        const Unlike unlike = against_the_rule(found, arms[arm].preset, whole_light, ray_sees);
        const bool met = unlike.seen > 100000 && unlike.blocked > 100000 && (!arms[arm].preset.reuse_final_ray || (unlike.kept > 100000 && unlike.kept_dark > 100000));
        const bool passed = unlike.Right() && met;
        part45 = part45 && passed;
        std::printf("%s 45 the light %s, %s: %s; new rays %zu seen, %zu blocked; answers kept %zu seen, %zu blocked\n", passed ? "PASS" : "FAIL", name, arms[arm].name,
                    told(unlike).c_str(), unlike.seen, unlike.blocked, unlike.kept, unlike.kept_dark);
      }
      for (const Fault& fault : FAULTS) {
        if (fault.pair != pair_build(build)) continue;
        Shaded found;
        CHECK(shade_with(with_mutant(build, L"rt_di_shade.hlsl", fault.from, fault.to), arms[fault.arm].preset, true, &found));
        const Unlike unlike = against_the_rule(found, arms[fault.arm].preset, whole_light, ray_sees);
        part45 = part45 && !unlike.Right();
        std::printf("%s 45 mutant (%s; %s; must be off): %s\n", unlike.Right() ? "FAIL" : "PASS", fault.what, arms[fault.arm].name, told(unlike).c_str());
      }
    }

    // Three frames of Standard, then one of Medium, over the open floor: the pixels without light. The host begins the history anew there;
    // CONTROL: it does not, and Medium takes the answers that Standard never stored for "blocked".
    scene_tlas = floor_scene.tlas.Get();
    fill(last_positions_texture.Get(), positions.data(), 16);
    for (uint32_t light = 0; light < LIGHTS; ++light) {
      previous[light >> 2] = (previous[light >> 2] & ~(0xFFu << ((light & 3) * 8))) | (light << ((light & 3) * 8));
    }
    keep_lights();
    const auto dark_after_change = [&](bool history, size_t* dark) {
      for (uint32_t frame = 0; frame < 4; ++frame) {
        torch_quality = (frame == 3) ? TorchQuality::MEDIUM : TorchQuality::OWN;
        if (!run(false, ANSWER_FRAME + 1 + frame, (frame == 0 || (frame == 3 && !history)) ? 0u : DI_HISTORY, &initial, &shaded, &slm, &skin)) return false;
        if (frame == 0) fill(origin_textures[0].Get(), read_texture(origin_textures[1].Get(), 8).data(), 8);
        last_array = arrays().shadingInputBufferIndex;
      }
      torch_quality = TorchQuality::OWN;
      last_array = 0;
      *dark = 0;
      for (size_t pixel = 0; pixel < PICTURE; ++pixel) *dark += (half(slm, pixel * 4) > 0.0) ? 0 : 1;
      return true;
    };
    size_t dark = 0;
    size_t dark_control = 0;
    CHECK(dark_after_change(false, &dark));
    CHECK(dark_after_change(true, &dark_control));
    const std::string host = text_of(helper + "rt_d3d12.hpp");
    const bool host_lines = host.find("if (di_preset.reuse_final_ray && !di_answers_kept_) {\n        di_history = false;\n      }\n") != std::string::npos
                            && host.find("        di_frame_ = decided.frame;\n        di_answers_kept_ = decided.answers_kept;\n") != std::string::npos
                            && host.find(".answers_kept = di_preset.reuse_final_ray,\n") != std::string::npos;
    const bool change = dark == 0 && dark_control > 100000 && host_lines;
    part45 = part45 && change;
    std::printf("%s 45 from Standard to Medium over the open floor: %zu pixels without light (must be 0), the host's lines found %d; CONTROL, the history kept: %zu (must be over 100000)\n",
                change ? "PASS" : "FAIL", dark, host_lines ? 1 : 0, dark_control);
    failures += part45 ? 0 : 1;
    previous.fill(0xFFFFFFFFu);
    listed_last = 0;
    const std::vector<uint8_t> no_origins(PICTURE * 8);
    fill(origin_textures[0].Get(), no_origins.data(), 8);
    fill(origin_textures[1].Get(), no_origins.data(), 8);
    fill(last_positions_texture.Get(), last_positions.data(), 16);
    CHECK(execute());
    staging.clear();
    if (only == "45") {
      std::printf(failures == 0 ? "ALL PASSED (parts 0 and 45 alone)\n" : "FAILED (parts 0 and 45 alone)\n");
      return failures == 0 ? 0 : 1;
    }
  }

  // 39. NRD's history confidence. It and parts 40 and 41 stand here, before the others, so that TW_RT_DI_ONLY can leave after them; what they change goes back.
  if (only != "41" && only != "46" && only != "47" && only != "rest") {
    constexpr uint32_t SIDE = 512;
    constexpr uint32_t GRID = (SIDE + 2) / 3;
    constexpr uint32_t TILES = SIDE / TILE;
    constexpr uint32_t TORCHES = 29;
    constexpr double LENS = 1.2;      // 1 / tan(half the picture)
    constexpr double WALL_Z = 8.0;    // from x -30 to 2, 5 m high; right of it the floor goes on for 200 m
    constexpr uint32_t PAN = 60;      // pixels a frame, 20 blocks
    using Double3 = std::array<double, 3>;
    const double pan_angle = std::atan(PAN / (SIDE * 0.5) / LENS);
    struct Eye {
      Double3 place = {0.0, 1.7, -2.0};
      double turn = 0.0;  // to the right
    };
    struct Torch {
      std::array<float, 4> place;
      std::array<float, 4> colour;
    };
    // A frame: its camera, its torches (numbers of `all`) and how bright each is, the box's x (none: no box), a board under torch 0.
    struct Frame {
      Eye eye;
      std::vector<uint32_t> torches;
      std::map<uint32_t, float> dimmed;
      std::optional<double> box;
      bool board = false;
      bool cut = false;       // it has no history
      bool left_out = false;  // the passes do not run: the next frame has no history
    };
    std::mt19937 draw(2760);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    std::vector<Torch> all(TORCHES);
    for (Torch& torch : all) {
      const float bright = 15.f + (35.f * unit(draw));
      torch = {.place = {-8.f + (18.f * unit(draw)), 0.8f + (1.6f * unit(draw)), 1.f + (6.f * unit(draw)), 5.f + (4.f * unit(draw))},
               .colour = {bright, bright * (0.5f + (0.3f * unit(draw))), bright * 0.3f, 1.f}};
    }
    all[0] = {.place = {-0.5f, 1.4f, 4.f, 8.f}, .colour = {150.f, 100.f, 45.f, 1.f}};
    std::vector<uint32_t> everyone(TORCHES);
    std::iota(everyone.begin(), everyone.end(), 0u);
    const std::vector<uint32_t> without_first(everyone.begin() + 1, everyone.end());

    using Uint4 = std::array<uint32_t, 4>;
    using Four = std::array<float, 4>;
    std::array<ComPtr<ID3D12Resource>, 2> places = {texture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT), texture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT)};
    std::array<ComPtr<ID3D12Resource>, 2> materials = {texture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_UINT), texture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_UINT)};
    std::array<ComPtr<ID3D12Resource>, 2> starts = {texture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT)};
    std::array<ComPtr<ID3D12Resource>, 2> luminance = {texture(SIDE, SIDE, DXGI_FORMAT_R16G16_FLOAT), texture(SIDE, SIDE, DXGI_FORMAT_R16G16_FLOAT)};
    std::array<ComPtr<ID3D12Resource>, 2> clean = {texture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT)};
    std::array<ComPtr<ID3D12Resource>, 2> gradients = {texture(GRID, GRID, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(GRID, GRID, DXGI_FORMAT_R16G16B16A16_FLOAT)};
    std::array<ComPtr<ID3D12Resource>, 2> confidences = {texture(GRID, GRID, DXGI_FORMAT_R8_UNORM), texture(GRID, GRID, DXGI_FORMAT_R8_UNORM)};
    const ComPtr<ID3D12Resource> blocks = texture(GRID, GRID, DXGI_FORMAT_R32G32B32A32_UINT);
    const ComPtr<ID3D12Resource> words = texture(SIDE, SIDE + (TILES * 2), DXGI_FORMAT_R32_UINT);
    const ComPtr<ID3D12Resource> no_words = texture(SIDE, SIDE + (TILES * 2), DXGI_FORMAT_R32_UINT);
    const ComPtr<ID3D12Resource> tile_sets = texture(TILES, TILES, DXGI_FORMAT_R32G32B32A32_UINT);
    const ComPtr<ID3D12Resource> suns = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    {
      const std::vector<uint32_t> zeros(size_t{SIDE} * (SIDE + (TILES * 2)), 0u);
      fill(no_words.Get(), zeros.data(), 4);
      const std::vector<Uint4> every_light(size_t{TILES} * TILES, {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu});
      fill(tile_sets.Get(), every_light.data(), 16);
      CHECK(execute());
    }

    const std::wstring nrd = std::wstring(repository.begin(), repository.end()) + L"\\build\\downloads\\nrd\\NRD_94d2fa2\\Shaders";
    const Shader gradient_shader = {.file = L"rt_di_gradient.hlsl", .defines = {L"PATH_DI", L"DI_PAIR"}};
    const Shader light_shader = {.file = L"rt_di_confidence.hlsl", .defines = {L"CONFIDENCE_LIGHT"}, .include = nrd};
    std::array<Pass, 4> picks;
    Pass blur, convert, exact_pass;
    CHECK(make_pass(shipped[0], &picks[0]) && make_pass(shipped[1], &picks[1]) && make_pass(shipped[2], &picks[2]));
    CHECK(make_pass({.file = L"rt_di_shade.hlsl", .defines = {L"PATH_DI", L"DI_PAIR"}}, &picks[3]));
    CHECK(make_pass({.file = L"rt_di_confidence.hlsl", .defines = {L"CONFIDENCE_BLUR"}}, &blur));
    CHECK(make_pass({.file = L"rt_di_confidence.hlsl", .defines = {L"CONFIDENCE_CONVERT"}}, &convert));
    CHECK(make_pass({.file = L"..\\..\\..\\..\\test\\tw_rt_di\\di_probe.hlsl", .defines = {L"PROBE_GRADIENT", L"PATH_DI", L"DI_PAIR"}}, &exact_pass));

    struct Rows {
      std::array<float, 16> rows;
      Double3 right, up, forward;
    };
    const auto rows_of = [&](const Eye& eye) {
      constexpr double DOWN = 0.25;
      Rows view;
      view.forward = {std::sin(eye.turn) * std::cos(DOWN), -std::sin(DOWN), std::cos(eye.turn) * std::cos(DOWN)};
      view.right = {std::cos(eye.turn), 0.0, -std::sin(eye.turn)};
      view.up = {std::sin(eye.turn) * std::sin(DOWN), std::cos(DOWN), std::cos(eye.turn) * std::sin(DOWN)};
      const auto row = [&](size_t at, const Double3& axis, double scale, double add) {
        double along = 0.0;
        for (size_t index = 0; index < 3; ++index) {
          view.rows[(at * 4) + index] = static_cast<float>(axis[index] * scale);
          along += axis[index] * eye.place[index];
        }
        view.rows[(at * 4) + 3] = static_cast<float>((-along * scale) + add);
      };
      row(0, view.right, LENS, 0.0);
      row(1, view.up, LENS, 0.0);
      row(2, view.forward, 0.0, 0.1);
      row(3, view.forward, 1.0, 0.0);
      return view;
    };
    // What the camera sees: each pixel's place with its distance, and its light surface.
    const auto draw_picture = [&](const Frame& frame, const Rows& view, std::vector<Four>* place, std::vector<Uint4>* material) {
      place->assign(size_t{SIDE} * SIDE, {0.f, 0.f, 0.f, 0.f});
      material->assign(size_t{SIDE} * SIDE, {0u, 0u, 0u, 0u});
      for (uint32_t y = 0; y < SIDE; ++y) {
        for (uint32_t x = 0; x < SIDE; ++x) {
          const double across = (((x + 0.5) / SIDE * 2.0) - 1.0) / LENS;
          const double over = (1.0 - ((y + 0.5) / SIDE * 2.0)) / LENS;
          Double3 way;
          for (size_t axis = 0; axis < 3; ++axis) way[axis] = view.forward[axis] + (view.right[axis] * across) + (view.up[axis] * over);
          double nearest = 1e30;
          Double3 normal = {};
          const auto met = [&](double t, const Double3& facing) {
            if (t > 0.0 && t < nearest) {
              nearest = t;
              normal = facing;
            }
          };
          const auto at = [&](double t, size_t axis) { return frame.eye.place[axis] + (way[axis] * t); };
          if (const double t = -frame.eye.place[1] / way[1]; way[1] < 0.0 && std::abs(at(t, 0)) < 200.0 && std::abs(at(t, 2)) < 200.0) met(t, {0.0, 1.0, 0.0});
          if (const double t = (WALL_Z - frame.eye.place[2]) / way[2]; way[2] > 0.0 && at(t, 0) > -30.0 && at(t, 0) < 2.0 && at(t, 1) > 0.0 && at(t, 1) < 5.0) met(t, {0.0, 0.0, -1.0});
          if (frame.box) {
            const std::array<std::array<double, 2>, 3> sides = {{{*frame.box - 0.5, *frame.box + 0.5}, {0.0, 1.0}, {4.5, 5.5}}};
            for (size_t axis = 0; axis < 3; ++axis) {
              const size_t face = (way[axis] > 0.0) ? 0 : 1;
              const double t = (sides[axis][face] - frame.eye.place[axis]) / way[axis];
              const size_t one = (axis + 1) % 3;
              const size_t two = (axis + 2) % 3;
              if (at(t, one) < sides[one][0] || at(t, one) > sides[one][1] || at(t, two) < sides[two][0] || at(t, two) > sides[two][1]) continue;
              Double3 facing = {};
              facing[axis] = (face == 0) ? -1.0 : 1.0;
              met(t, facing);
            }
          }
          if (nearest == 1e30) continue;
          const size_t pixel = (size_t{y} * SIDE) + x;
          double squared = 0.0;
          for (size_t axis = 0; axis < 3; ++axis) {
            (*place)[pixel][axis] = static_cast<float>(at(nearest, axis));
            squared += way[axis] * way[axis];
          }
          (*place)[pixel][3] = static_cast<float>(nearest * std::sqrt(squared));
          const auto byte = [&](size_t axis) { return static_cast<uint32_t>(std::lround((normal[axis] + 1.0) * 127.5)); };
          (*material)[pixel] = {byte(0) | (byte(1) << 8) | (byte(2) << 16) | (128u << 24), 180u | (180u << 8) | (180u << 16) | (10u << 24), 0x00FFFFFFu, 1u};
        }
      }
    };
    const auto build_scene = [&](const Frame& frame, Scene* scene) {
      std::vector<std::array<float, 3>> corners;
      const auto quad = [&](const Double3& from, const Double3& a, const Double3& b) {
        const auto corner = [&](double s, double t) {
          std::array<float, 3> place;
          for (size_t axis = 0; axis < 3; ++axis) place[axis] = static_cast<float>(from[axis] + (a[axis] * s) + (b[axis] * t));
          return place;
        };
        for (const auto& [s, t] : {std::pair{0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {0.0, 0.0}, {1.0, 1.0}, {0.0, 1.0}}) corners.push_back(corner(s, t));
      };
      quad({-200.0, 0.0, -200.0}, {400.0, 0.0, 0.0}, {0.0, 0.0, 400.0});
      quad({-30.0, 0.0, WALL_Z}, {32.0, 0.0, 0.0}, {0.0, 5.0, 0.0});
      if (frame.board) quad({all[0].place[0] - 1.0, all[0].place[1] - 0.2, all[0].place[2] - 1.0}, {2.0, 0.0, 0.0}, {0.0, 0.0, 2.0});
      if (frame.box) {
        const double x = *frame.box - 0.5;
        quad({x, 0.0, 4.5}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
        quad({x, 0.0, 5.5}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0});
        quad({x, 0.0, 4.5}, {0.0, 0.0, 1.0}, {0.0, 1.0, 0.0});
        quad({x + 1.0, 0.0, 4.5}, {0.0, 0.0, 1.0}, {0.0, 1.0, 0.0});
        quad({x, 1.0, 4.5}, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0});
      }
      return make_scene(corners, scene);
    };

    struct Found {
      std::array<std::vector<uint8_t>, 2> confidence;  // matte, shine
      std::array<std::vector<uint8_t>, 2> exact;
      std::vector<bool> lit;        // some torch lights the block, in one of its two frames
      std::vector<Four> surfaces;   // the block's place, w 1: it has one
      std::vector<bool> seen;       // that place is in the last frame's picture: NRD reads the matte light's confidence at the last places of its pixels alone
      bool finite = true;           // nothing in the change's two textures is not
    };
    constexpr size_t BLOCKS = size_t{GRID} * GRID;
    // What a part changes for its plays: the pages take no turns; more of the passes' flags; each frame's reservoirs and light to `shown`.
    bool pages_turn = true;
    uint32_t more_flags = 0;
    std::vector<std::vector<uint8_t>>* shown = nullptr;
    const auto& reservoir_at = place;
    const std::array<ComPtr<ID3D12Resource>, 2> light_seen = {texture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(SIDE, SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT)};
    bool keeps_last_scene = false;  // as the host with RT_SCENE_KEEP_LAST: each frame asks the scene of the one before
    // `frames` in turn; the last one's confidence. `whole_light`: with CONFIDENCE_LIGHT over the denoiser's output `clean`.
    const auto play = [&](const Shader& gradient_build, std::span<const Frame> frames, Pass* whole_light, Found* found) {
      Pass gradient_pass;
      if (!make_pass(gradient_build, &gradient_pass)) return false;
      last_array = 0;
      listed_first = 0;
      listed_last = 0;
      Rows last_view = {};
      Scene kept;
      for (uint32_t number = 0; number < frames.size(); ++number) {
        const Frame& frame = frames[number];
        const Frame& last_frame = frames[(number == 0) ? 0 : (number - 1)];
        const Rows view = rows_of(frame.eye);
        if (number == 0) last_view = view;
        const uint32_t now = number & 1u;
        Scene scene;
        if (!build_scene(frame, &scene)) return false;
        scene_tlas = scene.tlas.Get();
        last_scene_tlas = (keeps_last_scene && number != 0) ? kept.tlas.Get() : nullptr;
        std::vector<Four> place;
        std::vector<Uint4> material;
        draw_picture(frame, view, &place, &material);
        fill(places[now].Get(), place.data(), 16);
        fill(materials[now].Get(), material.data(), 16);
        std::vector<Four> sun_texels(16, {0.f, 0.f, 0.f, 0.f});
        sun_texels[1] = {static_cast<float>(frame.eye.place[0]), static_cast<float>(frame.eye.place[1]), static_cast<float>(frame.eye.place[2]), 1.f};
        sun_texels[2] = {1.f, 1.f, 1.f, 0.004f};
        fill(suns.Get(), sun_texels.data(), 16);
        // Each tile lists every torch.
        std::vector<uint32_t> tile_words(size_t{SIDE} * (SIDE + (TILES * 2)), 0u);
        for (uint32_t tile = 0; tile < TILES * TILES; ++tile) {
          for (uint32_t word = 0; word < 8; ++word) {
            uint32_t bytes = 0xFFFFFFFFu;
            for (uint32_t byte = 0; byte < 4; ++byte) {
              if (const uint32_t slot = (word * 4) + byte; slot < frame.torches.size()) bytes = (bytes & ~(0xFFu << (byte * 8))) | (slot << (byte * 8));
            }
            tile_words[(size_t{SIDE + ((tile / TILES) * 2) + (word >> 2)} * SIDE) + ((tile % TILES) * 4) + (word & 3)] = bytes;
          }
        }
        fill(words.Get(), tile_words.data(), 4);
        if (!execute()) return false;
        staging.clear();
        // The torches as the add-on sends them: without one no list goes out and the maps stay the last trace's (KeepListedLights).
        const std::vector<uint32_t> old_maps(maps_written, maps_written + (LISTED_ROOM * 2));
        light_total = static_cast<uint32_t>(frame.torches.size());
        previous.fill(0xFFFFFFFFu);
        for (uint32_t light = 0; light < light_total; ++light) {
          const uint32_t torch = frame.torches[light];
          lights[light] = all[torch].place;
          colours[light] = all[torch].colour;
          if (const auto dimmed = frame.dimmed.find(torch); dimmed != frame.dimmed.end()) {
            for (size_t channel = 0; channel < 3; ++channel) colours[light][channel] *= dimmed->second;
          }
          const auto before = std::ranges::find(last_frame.torches, torch);
          if (number != 0 && before != last_frame.torches.end()) {
            previous[light >> 2] = (previous[light >> 2] & ~(0xFFu << ((light & 3) * 8))) | (static_cast<uint32_t>(before - last_frame.torches.begin()) << ((light & 3) * 8));
          }
        }
        if (light_total != 0 || !last_frame.torches.empty()) listed_first = LISTED_ROOM - listed_first;
        listed_last = (number == 0) ? 0u : static_cast<uint32_t>(last_frame.torches.size());

        const std::map<std::string, Bound> bound = {
            {"positions", {places[now].Get()}},
            {"ambient_positions", {places[1 - now].Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
            {"sun", {suns.Get()}},
            {"light_mask", {words.Get(), DXGI_FORMAT_R32_UINT}},
            {"light_history[0]", {no_words.Get(), DXGI_FORMAT_R32_UINT}},
            {"light_history[1]", {no_words.Get(), DXGI_FORMAT_R32_UINT}},
            {"di_members", {tile_sets.Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
            {"light_surface", {materials[now].Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
            {"light_surface_previous", {materials[1 - now].Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
            {"di_reservoirs", {reservoirs.Get(), DXGI_FORMAT_UNKNOWN, layout.reservoirArrayPitch * ARRAYS, sizeof(RTXDI_PackedDIReservoir)}},
            {"di_offsets", {offsets.Get(), DXGI_FORMAT_R32G32_FLOAT, OFFSETS}},
            {"pair_diffuse", {light_seen[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
            {"pair_specular", {light_seen[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
            {"di_origin[0]", {starts[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
            {"di_origin[1]", {starts[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
            {"torch_luminance[0]", {luminance[0].Get(), DXGI_FORMAT_R16G16_FLOAT}},
            {"torch_luminance[1]", {luminance[1].Get(), DXGI_FORMAT_R16G16_FLOAT}},
            {"last_clean[0]", {clean[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
            {"last_clean[1]", {clean[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
            {"gradient[0]", {gradients[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
            {"gradient[1]", {gradients[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT}},
            {"block_surface", {blocks.Get(), DXGI_FORMAT_R32G32B32A32_UINT}},
            {"confidence[0]", {confidences[0].Get(), DXGI_FORMAT_R8_UNORM}},
            {"confidence[1]", {confidences[1].Get(), DXGI_FORMAT_R8_UNORM}},
        };
        const bool judged = number + 1 == frames.size();
        const auto give = [&](Pass* pass, uint32_t step = 0) {
          bind_pass(pass, bound);
          set_constants(pass, number + 1, ((number == 0 || frame.cut || last_frame.left_out) ? 0u : DI_HISTORY) | ((last_scene_tlas == nullptr) ? 0u : DI_LAST_SCENE) | more_flags, RECONSTRUCTED);
          if (light_total == 0) std::ranges::copy(old_maps, maps_written);
          set_uint(pass, "Settings", "width", SIDE);
          set_uint(pass, "Settings", "height", SIDE);
          set_uint(pass, "Settings", "light_tile_row", SIDE);
          set_bytes(pass, "Paths", "view_projection", view.rows.data(), sizeof(view.rows));
          set_bytes(pass, "Paths", "previous_view_projection", last_view.rows.data(), sizeof(last_view.rows));
          set_uint(pass, "Paths", "path_flags", (now == 1) ? 0u : 32768u);  // DiParity() is `now`
          if (has(*pass, "DiPass", "di_last_eye") && frame.eye.place != last_frame.eye.place) {
            const std::array<float, 3> last_eye = {static_cast<float>(last_frame.eye.place[0]), static_cast<float>(last_frame.eye.place[1]), static_cast<float>(last_frame.eye.place[2])};
            set_bytes(pass, "DiPass", "di_last_eye", last_eye.data(), sizeof(last_eye));
          } else if (has(*pass, "DiPass", "di_last_eye")) {
            constexpr std::array<float, 3> NOT_MOVED = {};
            set_bytes(pass, "DiPass", "di_last_eye", NOT_MOVED.data(), sizeof(NOT_MOVED));
          }
          constexpr std::array<uint32_t, 2> SIZE = {GRID, GRID};
          for (const char* const block : {"DiPass", "Confidence"}) {
            if (has(*pass, block, "confidence_grid")) set_bytes(pass, block, "confidence_grid", SIZE.data(), sizeof(SIZE));
          }
          set_uint(pass, "Confidence", "confidence_step", step);
        };
        const float shown_size = std::exchange(light_size, 0.f);  // each torch's light from its middle, as the exact sum's
        bool ran = true;
        for (Pass& pass : picks) {
          if (frame.left_out) break;
          give(&pass);
          ran = ran && dispatch(&pass, TILES, TILES);
        }
        if (ran && shown != nullptr && !frame.left_out) {
          std::vector<uint8_t>& bytes = shown->emplace_back();
          const std::vector<uint8_t> page = read_buffer(reservoirs.Get(), arrays().shadingInputBufferIndex * array_bytes, uint64_t{layout.reservoirBlockRowPitch} * (SIDE / 16) * sizeof(RTXDI_PackedDIReservoir));
          for (uint32_t y = 0; y < SIDE; ++y) {
            for (uint32_t x = 0; x < SIDE; ++x) {
              const auto first = page.begin() + static_cast<std::ptrdiff_t>(size_t{reservoir_at(x, y)} * sizeof(RTXDI_PackedDIReservoir));
              bytes.insert(bytes.end(), first, first + sizeof(RTXDI_PackedDIReservoir));
            }
          }
          for (const ComPtr<ID3D12Resource>& light : light_seen) {
            const std::vector<uint8_t> texels = read_texture(light.Get(), 8);
            bytes.insert(bytes.end(), texels.begin(), texels.end());
          }
        }
        constexpr UINT GROUPS = (GRID + 7) / 8;
        const auto to_confidence = [&](std::array<std::vector<uint8_t>, 2>* read) {
          for (uint32_t step = 1; ran && step <= 5; ++step) {
            give(&blur, step);
            ran = dispatch(&blur, GROUPS, GROUPS);
          }
          give(&convert);
          ran = ran && dispatch(&convert, GROUPS, GROUPS);
          for (size_t lobe = 0; lobe < 2; ++lobe) (*read)[lobe] = read_texture(confidences[lobe].Get(), 1);
        };
        if (judged) {
          last_scene_register = GRADIENT_LAST_SCENE_REGISTER;
          give(&gradient_pass);
          ran = ran && dispatch(&gradient_pass, GROUPS, GROUPS);
          if (whole_light != nullptr) {
            give(whole_light);
            ran = ran && dispatch(whole_light, GROUPS, GROUPS);
          }
          to_confidence(&found->confidence);
          for (const ComPtr<ID3D12Resource>& change : gradients) {
            const std::vector<uint8_t> halves = read_texture(change.Get(), 8);
            for (size_t value = 0; value < BLOCKS * 4; ++value) {
              uint16_t bits = 0;
              std::memcpy(&bits, halves.data() + (value * 2), 2);
              found->finite = found->finite && (bits & 0x7C00u) != 0x7C00u;
            }
          }
          give(&exact_pass);
          ran = ran && dispatch(&exact_pass, GROUPS, GROUPS);
          last_scene_register = LAST_SCENE_REGISTER;
          const std::vector<uint8_t> sums = read_texture(gradients[0].Get(), 8);
          to_confidence(&found->exact);
          const std::vector<uint8_t> stands = read_texture(blocks.Get(), 16);
          found->lit.assign(BLOCKS, false);
          found->surfaces.assign(BLOCKS, {});
          found->seen.assign(BLOCKS, false);
          for (size_t block = 0; block < BLOCKS; ++block) {
            Uint4 packed;
            std::memcpy(packed.data(), stands.data() + (block * 16), 16);
            if ((packed[3] >> 28) == 15u) continue;
            std::memcpy(found->surfaces[block].data(), packed.data(), 12);
            found->surfaces[block][3] = 1.f;
            const auto clip = [&](size_t row) {
              const Four& place = found->surfaces[block];
              return (view.rows[row * 4] * place[0]) + (view.rows[(row * 4) + 1] * place[1]) + (view.rows[(row * 4) + 2] * place[2]) + view.rows[(row * 4) + 3];
            };
            found->seen[block] = std::max(std::abs(clip(0)), std::abs(clip(1))) < clip(3);
            std::array<uint16_t, 4> sum;
            std::memcpy(sum.data(), sums.data() + (block * 8), 8);
            found->lit[block] = (sum[2] | sum[3]) != 0;
          }
        }
        light_size = shown_size;
        if (!ran) return false;
        if (pages_turn && !frame.left_out) {
          last_array = arrays().shadingInputBufferIndex;
        }
        last_view = view;
        kept = std::move(scene);
      }
      last_scene_tlas = nullptr;
      return true;
    };

    // The share of the lit blocks, both lobes, whose confidence rounds to at least .999; the worst of all.
    const auto calm = [&](const Found& found, uint32_t* worst) {
      size_t lit = 0;
      size_t right = 0;
      *worst = 255;
      for (size_t block = 0; block < BLOCKS; ++block) {
        if (!found.lit[block]) continue;
        for (const std::vector<uint8_t>& lobe : found.confidence) {
          ++lit;
          right += (lobe[block] == 255) ? 1 : 0;
          *worst = std::min<uint32_t>(*worst, lobe[block]);
        }
      }
      return 100.0 * static_cast<double>(right) / static_cast<double>(std::max<size_t>(lit, 1));
    };
    // The two areas under .5, both lobes, in percent: how much of the exact one ours has, how much of ours lies in the exact one (`moved`: ours
    // read so many blocks further right; `in_picture`: of the blocks that are still in the picture alone).
    const auto overlap = [&](const Found& found, size_t* exact_area, int moved, bool in_picture) {
      size_t shared = 0;
      size_t ours = 0;
      *exact_area = 0;
      for (size_t lobe = 0; lobe < 2; ++lobe) {
        for (int y = 0; y < static_cast<int>(GRID); ++y) {
          for (int x = 0; x < static_cast<int>(GRID); ++x) {
            if (in_picture && !found.seen[(size_t(y) * GRID) + x]) continue;
            const int from = x + moved;
            const bool low = from >= 0 && from < static_cast<int>(GRID) && found.confidence[lobe][(size_t(y) * GRID) + from] < 128;
            const bool exact_low = found.exact[lobe][(size_t(y) * GRID) + x] < 128;
            ours += low ? 1 : 0;
            *exact_area += exact_low ? 1 : 0;
            shared += (low && exact_low) ? 1 : 0;
          }
        }
      }
      return std::array<double, 2>{100.0 * static_cast<double>(shared) / static_cast<double>(std::max<size_t>(*exact_area, 1)),
                                   100.0 * static_cast<double>(shared) / static_cast<double>(std::max<size_t>(ours, 1))};
    };
    // The lit blocks' mean confidence, ours and the exact one.
    const auto means = [&](const Found& found) {
      std::array<double, 2> sums = {};
      size_t lit = 0;
      for (size_t block = 0; block < BLOCKS; ++block) {
        if (!found.lit[block]) continue;
        for (size_t lobe = 0; lobe < 2; ++lobe) {
          sums[0] += found.confidence[lobe][block] / 255.0;
          sums[1] += found.exact[lobe][block] / 255.0;
          ++lit;
        }
      }
      for (double& sum : sums) sum /= static_cast<double>(std::max<size_t>(lit, 1));
      return sums;
    };
    const auto mutant = [&](const wchar_t* file, const char* from, const char* to) {
      Shader changed = gradient_shader;
      changed.mutant = {file, from, to};
      return changed;
    };
    const auto still = [&](uint32_t frames, const std::vector<uint32_t>& torches) { return std::vector<Frame>(frames, Frame{.torches = torches}); };
    const auto say = [&](bool passed, const std::string& text) {
      std::printf("%s 39 %s\n", passed ? "PASS" : "FAIL", text.c_str());
      std::fflush(stdout);
      failures += passed ? 0 : 1;
    };
    constexpr const wchar_t* GRADIENT = L"rt_di_gradient.hlsl";
    constexpr uint32_t WARM = 8;
    constexpr size_t LEAST_AREA = 400;  // blocks x lobes: a smaller area proves nothing

    // U-1.
    std::vector<Frame> walk = still(WARM, everyone);
    for (uint32_t step = 1; step <= 3; ++step) {
      Frame frame = walk.back();
      frame.eye.turn += pan_angle;
      frame.eye.place[2] += 0.1;
      walk.push_back(frame);
    }
    const auto quiet = [&](const Shader& build, std::span<const Frame> frames, const char* what, bool must_pass) {
      Found found;
      if (!play(build, frames, nullptr, &found)) return false;
      uint32_t worst = 0;
      const double share = calm(found, &worst);
      const std::array<double, 2> mean = means(found);
      say((share >= 99.9) == must_pass, std::format("U-1 nothing changes, {}: {:.3f} % of the lit blocks at .999 or more ({}), the worst {:.3f}, the mean {:.5f}", what, share,
                                                    must_pass ? "at least 99.9" : "must be under 99.9", worst / 255.0, mean[0]));
      return true;
    };
    CHECK(quiet(gradient_shader, std::span(walk).first(WARM), "the camera still", true));
    CHECK(quiet(gradient_shader, walk, "a pan of 60 pixels with a walk", true));
    CHECK(quiet(mutant(GRADIENT, "(picked_last && any(di_last_eye != 0.f)) ? di_last_eye : eye", "eye"), walk, "MUTANT the eye of today for last surfaces, the walk", false));

    // U-2, U-3. `least_inside`: how much of our area must lie in the exact one. Ours is the larger one where light comes: a block takes the
    // brightest of its nine picks [NV: RTXDI FullSample ComputeGradients.hlsl], and a torch without a history stands at up to five times its
    // light in its first trace. Around a large area seen whole that is a twelfth of it (at least 90 stays), around a cut or smaller one an eighth.
    const auto area = [&](const Shader& build, std::span<const Frame> frames, const char* what, bool must_pass, int moved = 0, double least_inside = 90.0,
                          bool in_picture = false) {
      Found found;
      if (!play(build, frames, nullptr, &found)) return false;
      size_t exact_area = 0;
      const std::array<double, 2> shares = overlap(found, &exact_area, moved, in_picture);
      const std::array<double, 2> mean = means(found);
      say(exact_area >= LEAST_AREA && (shares[0] >= 90.0 && shares[1] >= least_inside) == must_pass,
          std::format("{}: of the exact area under .5, {} blocks x lobes{}, ours has {:.1f} % (at least 90), of ours {:.1f} % lie in it (at least {:.0f}){}; the mean {:.3f}, exact {:.3f}",
                      what, exact_area, in_picture ? " still in the picture" : "", shares[0], shares[1], least_inside, must_pass ? "" : ": one must be under", mean[0], mean[1]));
      return true;
    };
    std::vector<Frame> leaves = still(WARM, everyone);
    leaves.push_back(leaves.back());
    leaves.back().eye.turn += pan_angle;
    leaves.back().torches = without_first;
    CHECK(area(gradient_shader, leaves, "U-2 a torch leaves in a pan of 60 pixels", true));
    CHECK(area(gradient_shader, leaves, "U-2 MUTANT stored at today's pixels", false, -static_cast<int>(PAN / 3)));
    CHECK(area(mutant(GRADIENT, "picked_last ? DI_HISTORY_ARRAY : DI_SHADE_ARRAY", "DI_SHADE_ARRAY"), leaves, "U-2 MUTANT today's reservoirs for the last pick", false));
    page_count = 2;
    CHECK(area(gradient_shader, leaves, "U-2 MUTANT two reservoir pages", false));
    page_count = ARRAYS;
    pages_turn = false;
    CHECK(area(gradient_shader, leaves, "U-2 MUTANT the pages take no turns", false));
    pages_turn = true;
    std::vector<Frame> comes = still(WARM, without_first);
    comes.push_back(comes.back());
    comes.back().torches = everyone;
    std::vector<Frame> comes_walking = comes;
    comes_walking.back().eye.place[2] += 1.0;
    CHECK(area(gradient_shader, comes, "U-3 a torch comes on", true));
    CHECK(area(gradient_shader, comes_walking, "U-3 a torch comes on in a walk of 1 m", true, 0, 80.0, true));
    CHECK(area(mutant(GRADIENT, "if (now_most > most && now_most > before_most) {", "if (false) {"), comes, "U-3 MUTANT today's side left out", false));
    CHECK(area(mutant(GRADIENT, "abs(here.view_depth - clip.w) <=", "abs(here.view_depth - was.view_depth) <="), comes_walking, "U-3 MUTANT the last camera's depth, the walk", false, 0, 80.0, true));

    // U-4.
    const auto close_mean = [&](const Shader& build, std::span<const Frame> frames, const char* what, bool must_pass) {
      Found found;
      if (!play(build, frames, nullptr, &found)) return false;
      const std::array<double, 2> mean = means(found);
      say(mean[1] < 0.97 && (std::abs(mean[0] - mean[1]) <= 0.05) == must_pass,
          std::format("U-4 {}: the mean {:.3f}, exact {:.3f} ({})", what, mean[0], mean[1], must_pass ? "within .05" : "must be further off than .05"));
      return true;
    };
    std::vector<Frame> dims = still(WARM, everyone);
    dims.push_back(dims.back());
    dims.back().dimmed = {{0u, 0.5f}};
    std::vector<Frame> shaded = still(WARM, everyone);
    shaded.push_back(shaded.back());
    shaded.back().board = true;
    CHECK(close_mean(gradient_shader, dims, "a torch half as bright", true));
    CHECK(close_mean(gradient_shader, shaded, "a board before a torch", true));
    constexpr const char* RAY = "DiVisible(DiStart(surface, light_sample), light_sample.position, DiFace(surface, light_sample), !picked_last && (di_flags & DI_LAST_SCENE) != 0u)";
    CHECK(close_mean(mutant(GRADIENT, RAY, "true"), shaded, "MUTANT no ray, the board", false));

    // U-9.
    keeps_last_scene = true;
    std::vector<Frame> opened = still(WARM, everyone);
    for (Frame& frame : opened) frame.board = true;
    opened.push_back(opened.back());
    opened.back().board = false;
    CHECK(area(gradient_shader, opened, "U-9 a board before a torch leaves", true, 0, 80.0));
    CHECK(area(mutant(GRADIENT, RAY, "DiVisible(DiStart(surface, light_sample), light_sample.position, DiFace(surface, light_sample))"), opened, "U-9 MUTANT this trace's scene for both picks", false, 0, 80.0));
    CHECK(area(mutant(L"rt_di_surface.hlsli", "query.TraceRayInline(scene_previous,", "query.TraceRayInline(scene,"), opened,
               "U-9 MUTANT this trace's scene bound as the last", false, 0, 80.0));
    CHECK(area(mutant(L"rt_scene.hlsli", "RaytracingAccelerationStructure scene_previous : register(t47);", "#define scene_previous smoke_scene"), opened,
               "U-9 MUTANT the last scene looked for in the smoke's register", false, 0, 80.0));
    CHECK(close_mean(gradient_shader, shaded, "a board before a torch, the last scene kept", true));
    CHECK(close_mean(mutant(GRADIENT, "!picked_last && (di_flags", "(di_flags"), shaded, "MUTANT the last scene for both picks, the board", false));
    CHECK(quiet(gradient_shader, walk, "a pan of 60 pixels with a walk, the last scene kept", true));
    keeps_last_scene = false;

    // U-5: torches 3 m up, so that the box's shadow stays near it.
    {
      const std::vector<Torch> low = all;
      for (Torch& torch : all) torch.place[1] = 3.f;
      std::vector<Frame> moves = still(WARM + 2, everyone);
      for (size_t frame = 0; frame < moves.size(); ++frame) moves[frame].box = 1.0 + (0.05 * static_cast<double>(frame));
      const double box = *moves.back().box;
      const auto beside = [&](const Shader& build, const char* what, bool judged) {
        Found found;
        if (!play(build, moves, nullptr, &found)) return false;
        std::vector<uint32_t> ground;
        std::vector<uint32_t> near_box;
        for (size_t block = 0; block < BLOCKS; ++block) {
          if (!found.lit[block]) continue;
          const Four& place = found.surfaces[block];
          const double off = std::hypot(std::max(std::abs(place[0] - box) - 0.5, 0.0), std::max(std::abs(place[2] - 5.0) - 0.5, 0.0));
          const bool on_box = off < 0.06 && place[1] > 0.01f;
          for (const std::vector<uint8_t>& lobe : found.confidence) {
            if (on_box) near_box.push_back(lobe[block]);
            if (off >= 3.0 && place[1] < 0.01f) ground.push_back(lobe[block]);
          }
        }
        std::ranges::sort(ground);
        std::ranges::sort(near_box);
        if (ground.size() < 1000) return tw_test::TranslatesAhead();  // no pass has run there: no surface
        const double hundredth = ground[ground.size() / 100] / 255.0;
        const std::string text = std::format("U-5 {}: the ground 3 m off a box that moves: 99 in 100 blocks at {:.3f} or more (at least .95), the worst {:.3f}; the box's own middle {:.3f} ({} blocks x lobes)",
                                             what, hundredth, ground.front() / 255.0, near_box.empty() ? 1.0 : near_box[near_box.size() / 2] / 255.0, near_box.size());
        if (judged) {
          say(hundredth >= 0.95, text);
        } else {
          std::printf("TOLD 39 %s\n", text.c_str());
        }
        return true;
      };
      CHECK(beside(gradient_shader, "shipped", true));
      keeps_last_scene = true;
      CHECK(beside(gradient_shader, "the last scene kept", false));
      keeps_last_scene = false;
      CHECK(beside(mutant(GRADIENT, "if (SurfaceGone(float4(was.position, was.depth), was.origin, was.face)) continue;", ""), "SurfaceGone left out", false));
      all = low;
    }

    // U-7: the denoiser's last output holds infinity and NaN, a torch is a million times as bright: as without that output, nothing is not finite.
    {
      std::vector<std::array<uint16_t, 4>> bad(size_t{SIDE} * SIDE);
      for (size_t pixel = 0; pixel < bad.size(); ++pixel) {
        const uint16_t value = ((pixel & 1) != 0) ? 0x7C00u : 0x7E00u;
        bad[pixel] = {value, value, value, value};
      }
      fill(clean[0].Get(), bad.data(), 8);
      fill(clean[1].Get(), bad.data(), 8);
      CHECK(execute());
      std::vector<Frame> bright = leaves;
      for (Frame& frame : bright) frame.dimmed = {{5u, 1.0e6f}};
      Found without;
      CHECK(play(gradient_shader, bright, nullptr, &without));
      const auto unfinished = [&](const Shader& build, const char* what, bool must_pass) {
        Pass light;
        Found found;
        if (!make_pass(build, &light) || !play(gradient_shader, bright, &light, &found)) return false;
        size_t apart = 0;
        for (size_t lobe = 0; lobe < 2; ++lobe) {
          for (size_t block = 0; block < BLOCKS; ++block) apart += (found.confidence[lobe][block] != without.confidence[lobe][block]) ? 1 : 0;
        }
        say((found.finite && apart == 0) == must_pass, std::format("U-7 {}: {} blocks x lobes other than without that light, the change's textures {} ({})", what, apart,
                                                                   found.finite ? "finite" : "NOT finite", must_pass ? "0, finite" : "must fail"));
        return true;
      };
      CHECK(unfinished(light_shader, "light that is not finite, a torch of a million", true));
      Shader unchecked = light_shader;
      unchecked.mutant = {L"rt_di_confidence.hlsl", "select(isfinite(whole), whole, 0.f)", "whole"};
      CHECK(unfinished(unchecked, "MUTANT the check left out", false));
    }

    // U-8.
    {
      std::vector<Frame> dark = still(WARM, everyone);
      dark.push_back(dark.back());
      dark.back().torches.clear();
      const auto gone = [&](const Shader& build, const char* what, bool must_pass) {
        Found found;
        if (!play(build, dark, nullptr, &found)) return false;
        // Each lobe where the exact confidence is 0: a lobe with next to no light has nothing to forget (NVIDIA's bias for the dark: 1).
        for (size_t lobe = 0; lobe < 2; ++lobe) {
          size_t lit = 0;
          size_t forgets = 0;
          size_t left_out = 0;
          uint32_t most = 0;
          uint32_t most_left_out = 0;
          for (size_t block = 0; block < BLOCKS; ++block) {
            if (!found.lit[block]) continue;
            if (found.exact[lobe][block] != 0) {
              most_left_out = std::max<uint32_t>(most_left_out, found.exact[lobe][block]);
              ++left_out;
              continue;
            }
            most = std::max<uint32_t>(most, found.confidence[lobe][block]);
            forgets += (found.confidence[lobe][block] <= 2) ? 1 : 0;
            ++lit;
          }
          const double share = 100.0 * static_cast<double>(forgets) / static_cast<double>(std::max<size_t>(lit, 1));
          say(lit > 1000 && (share >= 99.9) == must_pass, std::format("U-8 {}, {}: {:.3f} % of {} blocks under .01 ({}), the highest {:.3f}; left out {}, exact up to {:.3f}", what,
                                                                      (lobe == 0) ? "matte" : "shine", share, lit, must_pass ? "at least 99.9" : "must be under 99.9", most / 255.0,
                                                                      left_out, most_left_out / 255.0));
        }
        return true;
      };
      CHECK(gone(gradient_shader, "every torch leaves", true));
      CHECK(gone(mutant(L"rt_rtxdi_bridge.hlsli", "} else if (light.last || light.index < listed_lights) {", "} else {"), "MUTANT \"no torch\" by the index alone", false));
    }

    // 40.
    {
      std::vector<Frame> frames = still(3, everyone);
      for (uint32_t step = 0; step < 3; ++step) {
        Frame frame = frames.back();
        frame.eye.turn += pan_angle;
        frame.eye.place[2] += 0.1;
        frames.push_back(frame);
      }
      frames.push_back(frames.back());
      frames.back().eye.turn += pan_angle;
      frames.back().torches = without_first;
      frames.push_back(frames.back());
      frames.back().eye = {.place = {3.0, 2.2, -1.0}, .turn = -0.6};
      frames.back().cut = true;
      frames.push_back(frames.back());
      frames.back().cut = false;
      frames.push_back(frames.back());
      frames.back().left_out = true;
      frames.push_back(frames.back());
      frames.back().left_out = false;
      frames.push_back(frames.back());
      using Bytes = std::vector<std::vector<uint8_t>>;
      const auto played = [&](uint32_t pages, uint32_t flags, Bytes* bytes) {
        page_count = pages;
        more_flags = flags;
        shown = bytes;
        Found unread;
        const bool ran = play(gradient_shader, frames, nullptr, &unread);
        page_count = ARRAYS;
        more_flags = 0;
        shown = nullptr;
        return ran;
      };
      // The frames that are not the same.
      const auto unlike = [](const Bytes& a, const Bytes& b) {
        size_t off = (a.size() == b.size()) ? 0 : 1;
        for (size_t frame = 0; frame < std::min(a.size(), b.size()); ++frame) off += (a[frame] == b[frame]) ? 0 : 1;
        return off;
      };
      struct Arm {
        const char* name;
        uint32_t flags;
        Bytes three;
      };
      std::array<Arm, 3> arms = {{{"both reuse passes", 0, {}}, {"no temporal pass", DI_NO_TEMPORAL, {}}, {"no spatial pass", DI_NO_SPATIAL, {}}}};
      for (Arm& arm : arms) {
        Bytes two;
        CHECK(played(3, arm.flags, &arm.three) && played(2, arm.flags, &two));
        size_t picked = 0;
        for (size_t pixel = 0; pixel < size_t{SIDE} * SIDE; ++pixel) {
          RTXDI_PackedDIReservoir reservoir;
          std::memcpy(&reservoir, two.back().data() + (pixel * sizeof(reservoir)), sizeof(reservoir));
          picked += ((reservoir.lightData & 0x80000000u) != 0 && reservoir.weight > 0.f) ? 1 : 0;
        }
        const size_t off = unlike(two, arm.three);
        const bool other = &arm == arms.data() || unlike(arm.three, arms[0].three) >= 6;  // a frame without a history has no temporal pass in both
        const bool passed = off == 0 && two.size() == frames.size() - 1 && picked >= 50000 && other;
        std::printf("%s 40 two reservoir pages, %s: %zu of %zu frames unlike those with three (must be 0; %zu pixels with a torch in the last%s)\n", passed ? "PASS" : "FAIL", arm.name, off, two.size(),
                    picked, other ? "" : "; NOT another picture than with both");
        std::fflush(stdout);
        failures += passed ? 0 : 1;
      }
      struct Fault {
        const char* name;
        size_t pass;
        const char* page;    // rt_di_surface.hlsli's
        const char* right;   // RTXDI_DIBufferIndices'
        const char* wrong;
        size_t arm;
      };
      const std::array<Fault, 4> faults = {{{"the spatial pass writes the scratch page", 2, "DI_SHADE_ARRAY", "shadingInputBufferIndex", "temporalResamplingOutputBufferIndex", 0},
                                            {"the shading reads the scratch page", 3, "DI_SHADE_ARRAY", "shadingInputBufferIndex", "temporalResamplingOutputBufferIndex", 0},
                                            {"the initial pass writes the history's page", 0, "DI_INITIAL_ARRAY", "initialSamplingOutputBufferIndex", "temporalResamplingInputBufferIndex", 1},
                                            {"the temporal pass writes the history's page", 1, "DI_TEMPORAL_ARRAY", "temporalResamplingOutputBufferIndex", "temporalResamplingInputBufferIndex", 2}}};
      for (const Fault& fault : faults) {
        Shader changed = (fault.pass == 3) ? Shader{.file = L"rt_di_shade.hlsl", .defines = {L"PATH_DI", L"DI_PAIR"}} : shipped[fault.pass];
        const std::string line = std::format("#define {} di_settings.bufferIndices.", fault.page);
        changed.mutant = {L"rt_di_surface.hlsli", line + fault.right, line + fault.wrong};
        Pass planted;
        Bytes bytes;
        CHECK(make_pass(changed, &planted));
        std::swap(picks[fault.pass], planted);
        const bool ran = played(2, arms[fault.arm].flags, &bytes);
        std::swap(picks[fault.pass], planted);
        CHECK(ran);
        const size_t off = unlike(bytes, arms[fault.arm].three);
        std::printf("%s 40 MUTANT %s, %s: %zu of %zu frames unlike (must be > 0)\n", off > 0 ? "PASS" : "FAIL", fault.name, arms[fault.arm].name, off, bytes.size());
        std::fflush(stdout);
        failures += off > 0 ? 0 : 1;
      }
    }
    scene_tlas = floor_scene.tlas.Get();
    lights = {};
    colours = {};
    for (uint32_t light = 0; light < LIGHTS; ++light) {
      lights[light] = {1.6f, 2.f, 0.9f, 20.f};
      colours[light] = {1.f, 1.f, 1.f, 1.f};
    }
    previous.fill(0xFFFFFFFFu);
    light_total = LIGHTS;
    last_array = 0;
    listed_first = 0;
    listed_last = 0;
  }
  if (only == "39") {
    std::printf(failures == 0 ? "ALL PASSED (parts 0, 39 and 40 alone)\n" : "FAILED (parts 0, 39 and 40 alone)\n");
    return failures == 0 ? 0 : 1;
  }

  // 41. The sky in the memory: the game's cube, bluer from above, beside part 27's sun. In its frame 46, the arms and mutants with smoke, and 47, those with the shine's share.
  if (only != "rest") {
    using namespace twattila::dlaa_helper;
    constexpr uint32_t SETTLE = 32;
    constexpr uint32_t BLOCKS = 16;
    constexpr uint32_t PARITY = 32768;           // rt_camera.hlsli PATH_AMBIENT_PARITY
    constexpr uint32_t AMBIENT = 262144;         // rt_sky.hlsli PATH_AMBIENT
    constexpr uint32_t GAME_SCALE = 1073741824;  // PATH_KEEP_CUBE
    constexpr float SUN_CONE = 0.02f;
    constexpr uint32_t SKY_ROWS = 32;
    constexpr uint32_t SKIN_ROWS = 1960;   // from here skin whose normal leans 63 degrees off the ground's
    constexpr uint32_t PLAIN_ROWS = 2040;  // from here surfaces without a light model
    constexpr float WALL_FROM = 2.9f;      // the wall stands at 3.25 m, half a metre high
    constexpr float FAR_ROOF = 40.f;
    constexpr float SHORT_REACH = 25.f;
    constexpr double BAR = 0.005;
    // The camera of `positions`, 6 m up and looking down, its near plane 0.5 m.
    constexpr std::array<Float4, 4> LOOKING_DOWN = {{{3.75f, 0.f, 0.f, -6.f}, {0.f, 0.f, -20.f / 3.f, 6.f}, {0.f, -1.f, 0.f, 5.5f}, {0.f, -1.f, 0.f, 6.f}}};
    constexpr std::array<Float4, 4> FROM_EYE = {{{3.75f, 0.f, 0.f, 0.f}, {0.f, 0.f, -20.f / 3.f, 0.f}, {0.f, -1.f, 0.f, -0.5f}, {0.f, -1.f, 0.f, 0.f}}};  // the same, places from it
    const auto add_flat = [](std::vector<std::array<float, 3>>* to, float x0, float z0, float x1, float z1, float y) {
      const std::array<std::array<float, 3>, 6> quad = {{{x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z0}, {x1, y, z1}, {x0, y, z1}}};
      to->insert(to->end(), quad.begin(), quad.end());
    };
    std::vector<std::array<float, 3>> solid = triangles;
    const std::array<std::array<float, 3>, 6> wall = {{{3.25f, 0.f, -2.f}, {3.25f, 0.f, 4.f}, {3.25f, 0.5f, 4.f}, {3.25f, 0.f, -2.f}, {3.25f, 0.5f, 4.f}, {3.25f, 0.5f, -2.f}}};
    solid.insert(solid.end(), wall.begin(), wall.end());
    constexpr float CARD = 0.015f;
    const auto cards_at = [&](float height) {
      std::vector<std::array<float, 3>> cards;
      for (int row = 0; row < 94; ++row) {
        for (int column = row % 2; column < 54; column += 2) {
          const float x = 1.4f + (CARD * static_cast<float>(column));
          const float z = 0.4f + (CARD * static_cast<float>(row));
          add_flat(&cards, x, z, x + CARD, z + CARD, height);
        }
      }
      return cards;
    };
    std::vector<std::array<float, 3>> roofed = triangles;
    add_flat(&roofed, -300.f, -300.f, 300.f, 300.f, FAR_ROOF);
    // The same from the eye, its cards 4 mm over the floor: the torches' rays start 9 mm up at 6 m, over them, the paths' 0.2 mm (a quarter of a pixel), under.
    const auto from_eye = [&](std::vector<std::array<float, 3>> corners) {
      for (auto& corner : corners) {
        for (size_t axis = 0; axis < 3; ++axis) corner[axis] -= camera[axis];
      }
      return corners;
    };
    Scene shade_scene;
    Scene roof_scene;
    Scene eye_scene;
    Scene eye_cloth_scene;
    CHECK(make_scene(solid, &shade_scene, cards_at(0.4f)));
    CHECK(make_scene(roofed, &roof_scene));
    CHECK(make_scene(from_eye(solid), &eye_scene, from_eye(cards_at(0.004f))));
    std::vector<std::array<float, 3>> both_sides = cards_at(0.004f);
    const std::vector<std::array<float, 3>> under = cards_at(-0.004f);
    both_sides.insert(both_sides.end(), under.begin(), under.end());
    CHECK(make_scene(from_eye(solid), &eye_cloth_scene, from_eye(both_sides)));
    std::vector<Float4> placed = positions;
    std::fill_n(placed.begin(), size_t{SKY_ROWS} * WIDTH, Float4{});
    std::vector<Float4> placed_from_eye = placed;
    for (size_t pixel = size_t{SKY_ROWS} * WIDTH; pixel < placed_from_eye.size(); ++pixel) {
      for (size_t axis = 0; axis < 3; ++axis) placed_from_eye[pixel][axis] -= camera[axis];
    }
    std::vector<Float4> came = placed;
    for (size_t pixel = size_t{SKY_ROWS} * WIDTH; pixel < came.size(); ++pixel) {
      came[pixel][1] -= 0.02f;
      came[pixel][3] = std::hypot(came[pixel][0] - camera[0], camera[1] + 0.02f, came[pixel][2] - camera[2]);
    }
    std::vector<std::array<uint32_t, 4>> kinds_of_surface = surface;
    // The ones without a light model lean as the skin does: their own ray goes about the drawn normal.
    for (size_t pixel = size_t{SKIN_ROWS} * WIDTH; pixel < kinds_of_surface.size(); ++pixel) {
      kinds_of_surface[pixel][0] = (kinds_of_surface[pixel][0] & 0xFF000000u) | 17u | (186u << 8) | (102u << 16);
      kinds_of_surface[pixel][3] = (pixel < size_t{PLAIN_ROWS} * WIDTH) ? 3 : 0;
    }
    // The drawn arm's: every surface's triangle the floor's, looking up; the ones without a light model a sheet seen from behind, its normal the other side's.
    std::vector<std::array<uint32_t, 4>> kinds_behind = kinds_of_surface;
    for (size_t pixel = size_t{PLAIN_ROWS} * WIDTH; pixel < kinds_behind.size(); ++pixel) kinds_behind[pixel][0] = (kinds_behind[pixel][0] & 0xFF000000u) | 127u | (127u << 16);
    std::vector<uint32_t> drawn_up(size_t{WIDTH} * HEIGHT, tw_test::DrawnNormal({0.0, 1.0, 0.0}, false));
    std::fill_n(drawn_up.begin(), size_t{SKY_ROWS} * WIDTH, 0u);
    const ComPtr<ID3D12Resource> drawn_faces = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT);
    ComPtr<ID3D12Resource> last_drawn_faces;  // the last trace's in the third slice (rt_camera.hlsli LastTraceFace)
    {
      const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      D3D12_RESOURCE_DESC desc = drawn_faces->GetDesc();
      desc.DepthOrArraySize = 3;
      CHECK(SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&last_drawn_faces))));
      fill(drawn_faces.Get(), drawn_up.data(), 4);
      CHECK(execute());
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = last_drawn_faces.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 2};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = drawn_faces.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
      list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      CHECK(execute());
    }
    std::vector<Float4> day = sun;
    const float length = std::sqrt(0.36f + 1.f + 0.04f);
    day[0] = {0.6f / length, 1.f / length, 0.2f / length, 1.f};
    day[2] = {2.f, 1.8f, 1.5f, 0.004f};  // as the game has it, 500 x 0.004: its own share beside the sky's is what the pick weighs
    // The game's cube (+x, -x, +y, -y, +z, -z), its scale in the second one's w, Attila's form in the fourth's.
    day[3] = {0.36f, 0.36f, 0.40f, 1.f};
    day[4] = {0.24f, 0.28f, 0.36f, 1.44f};
    day[5] = {0.42f, 0.52f, 0.72f, 0.f};
    day[6] = {0.12f, 0.11f, 0.09f, 1.f};
    day[7] = {0.30f, 0.32f, 0.38f, 0.f};
    day[8] = {0.28f, 0.31f, 0.37f, 0.f};
    std::vector<Float4> day_from_eye = day;
    day_from_eye[1] = {0.f, 0.f, 0.f, 1.f};
    std::vector<Float4> day_from_below = day;
    for (size_t channel = 0; channel < 3; ++channel) std::swap(day_from_below[5][channel], day_from_below[6][channel]);
    std::vector<Float4> night = day;  // the same sun from under the floor
    night[0][1] = -day[0][1];
    const auto open_to = [&day](size_t side) { return 1.44 * ((0.2126 * day[side][0]) + (0.7152 * day[side][1]) + (0.0722 * day[side][2])); };
    const double open_sky = open_to(5);
    // The same picture as cloth but for the skin: also what has no model, whose sky the last pass draws by itself.
    std::vector<std::array<uint32_t, 4>> cloth_surface = kinds_of_surface;
    for (size_t pixel = 0; pixel < cloth_surface.size(); ++pixel) cloth_surface[pixel][3] |= (cloth_surface[pixel][3] == 3) ? 0u : 0x100u;
    // That cloth with a drawn normal of (0.6, -0.8, 0): away from the camera, and no plane's (rt_scene.hlsli Planar), so its starts stand toward it.
    std::vector<std::array<uint32_t, 4>> turned_surface = cloth_surface;
    for (auto& texel : turned_surface) {
      if (texel[3] != 3) texel[0] = (texel[0] & 0xFF000000u) | 204u | (26u << 8) | (128u << 16);
    }
    // The same picture under the pick's least colour (rt_rtxdi_bridge.hlsli): a base colour of 40 of 255.
    std::vector<std::array<uint32_t, 4>> dark_surface = kinds_of_surface;
    for (auto& texel : dark_surface) texel[1] = (texel[1] & 0xFF000000u) | 0x282828u;
    // Part 47's, seen from 1.2 m up and 6 to 9 m away: smooth plastic, cloth in the cards' columns, half metal in the wall's, and skin, all with the floor's own normal.
    std::vector<std::array<uint32_t, 4>> shiny_surface = kinds_of_surface;
    for (size_t pixel = 0; pixel < size_t{PLAIN_ROWS} * WIDTH; ++pixel) {
      const float x = placed[pixel][0];
      const uint32_t up = surface[pixel][0] & 0x00FFFFFFu;
      if (pixel >= size_t{SKIN_ROWS} * WIDTH) {
        shiny_surface[pixel] = {up | (120u << 24), 200u | (150u << 8) | (120u << 16) | (60u << 24), 0x00008000u, 3u};
      } else if (x >= WALL_FROM) {
        shiny_surface[pixel] = {up | (90u << 24), 180u | (150u << 8) | (90u << 16) | (200u << 24), 0x005AB4FFu, 1u};
      } else if (x >= 1.4f && x < 2.2f) {
        shiny_surface[pixel] = {up | (60u << 24), 180u | (180u << 8) | (180u << 16) | (40u << 24), 0x00FFFFFFu, 0x101u};
      } else {
        shiny_surface[pixel] = {up | (200u << 24), 180u | (180u << 8) | (180u << 16) | (12u << 24), 0x00FFFFFFu, 1u};
      }
    }
    // What the shine leaves of a light alike all round, by the sums over its lobe: before cloth and behind it.
    const auto shine_leaves = [&](size_t pixel) {
      const std::array<uint32_t, 4>& texel = shiny_surface[pixel];
      const auto part = [&](size_t word, uint32_t axis) { return static_cast<double>((texel[word] >> (8 * axis)) & 0xFFu) / 255.0; };
      constexpr std::array<double, 3> EYE = {-6.0, 1.2, 0.9};  // low_day's
      std::array<double, 3> normal = {};
      std::array<double, 3> view = {};
      for (uint32_t axis = 0; axis < 3; ++axis) {
        normal[axis] = (part(0, axis) * 2.0) - 1.0;
        view[axis] = EYE[axis] - placed[pixel][axis];
      }
      const double cosine = std::inner_product(normal.begin(), normal.end(), view.begin(), 0.0) / (std::hypot(normal[0], normal[1], normal[2]) * std::hypot(view[0], view[1], view[2]));
      const double gloss = part(0, 3);
      const double roughness = 1.0 - ((gloss <= 0.0031308) ? (12.92 * gloss) : ((1.055 * std::pow(gloss, 1.0 / 2.4)) - 0.055));
      const bool skin = (texel[3] & 0xFFu) == 3u;
      const auto f0 = [&](uint32_t axis) { return part(1, 3) * (skin ? 1.0 : part(2, axis)); };
      const tw_lobe::Split split(roughness, std::max({f0(0), f0(1), f0(2)}), f0(1));
      const double whole = skin ? 1.0 : split.GameColour();
      return std::array{split.FrontWhole(cosine) * whole, split.Behind(cosine) * whole};
    };
    const ComPtr<ID3D12Resource> lobe_table = texture(lobe_weight::SIZE, lobe_weight::SIZE, DXGI_FORMAT_R16G16_UNORM);
    fill(lobe_table.Get(), lobe_weight::TEXELS.data(), 4);
    std::vector<Float4> low_day = day;
    low_day[1] = {-6.f, 1.2f, 0.9f, 1.f};
    const auto kept_kinds_of_lights = kinds;
    const auto kept_lists = tile_lists;
    for (uint32_t light = 0; light < 29; ++light) {
      lights[light] = {0.3f + (0.09f * static_cast<float>(light)), 1.6f, 0.2f + (0.05f * static_cast<float>((light * 11) % 29)), 20.f};
      colours[light] = {250.f, 150.f, 75.f, 1.f};
    }
    light_size = 0.f;
    const ComPtr<ID3D12Resource> share = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
    const ComPtr<ID3D12Resource> seen_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
    const ComPtr<ID3D12Resource> sky_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const std::array<ComPtr<ID3D12Resource>, 2> starts = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT)};
    fill(seen_texture.Get(), std::vector<uint8_t>(size_t{WIDTH} * HEIGHT, 77).data(), 1);
    fill(positions_texture.Get(), placed.data(), 16);
    fill(surface_texture.Get(), kinds_of_surface.data(), 16);
    fill(previous_surface_texture.Get(), kinds_of_surface.data(), 16);
    fill(sun_texture.Get(), day.data(), 16);
    CHECK(execute());
    // The scale learned before Path-Traced Ambient (rt_sky.hlsli light_kept), another one than the game's.
    const std::array<Float4, 5> learned = {{{0.4f, 0.4f, 0.4f, 1.f}, {}, {0.8f, 0.9f, 1.1f, 1.f}, {}, {}}};
    const ComPtr<ID3D12Resource> light_kept = default_buffer(learned.data(), sizeof(learned));

    // The sky's map as the helper binds it (rt_env.hlsli): a cube of the light along a direction, its importance with every MIP and the record.
    struct EnvFit {
      std::array<uint32_t, 2> changed = {};
      uint32_t form;
      float scale;
      Float4 base;
      std::array<Float4, 3> linear_part;
      std::array<Float4, 3> quadratic;
      std::array<Float4, 3> crossed;
      std::array<uint32_t, 4> picture = {};
      std::array<Float4, 6> cube = {};
    };
    static_assert(sizeof(EnvFit) == 288);
    struct SkyMap {
      ComPtr<ID3D12Resource> cube;
      ComPtr<ID3D12Resource> importance;
      ComPtr<ID3D12Resource> record;
      std::vector<float> chances;  // the importance's MIP 0
    };
    constexpr uint32_t CUBE_SIDE = 128;
    constexpr uint32_t MAP_SIDE = 1024;  // ENV_IMPORTANCE_SIZE
    constexpr uint32_t MAP_MIPS = 11;
    constexpr uint32_t SKY_PICKS = 1024 * 128;  // SkyTiles', behind as many of the torches' powers
    const auto make_map = [&](const EnvFit& record, float lobe, SkyMap* map, double turn = 1.0) {  // -1: its importance turned half round
      // The fitted map's light, and `lobe` times (1, 0.9, 0.7) more within some 8 degrees of a direction 35 degrees up.
      const auto light_along = [&](const std::array<double, 3>& way) {
        constexpr std::array<double, 3> LOBE = {-0.7094, 0.5736, 0.4096};
        constexpr std::array<double, 3> TINT = {1.0, 0.9, 0.7};
        const double near_lobe = lobe * std::exp(((way[0] * LOBE[0]) + (way[1] * LOBE[1]) + (way[2] * LOBE[2]) - 1.0) * 100.0);
        Float4 light = {0.f, 0.f, 0.f, 1.f};
        for (size_t colour = 0; colour < 3; ++colour) {
          double sum = record.base[colour] + (near_lobe * TINT[colour]);
          for (size_t axis = 0; axis < 3; ++axis) sum += record.linear_part[axis][colour] * way[axis];
          light[colour] = static_cast<float>(sum);
        }
        return light;
      };
      map->cube = texture(CUBE_SIDE, CUBE_SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
      for (uint32_t face = 0; face < 6; ++face) {
        std::vector<std::array<uint16_t, 4>> texels(size_t{CUBE_SIDE} * CUBE_SIDE);
        for (size_t texel = 0; texel < texels.size(); ++texel) {
          const double x = ((static_cast<double>(texel % CUBE_SIDE) + 0.5) * 2.0 / CUBE_SIDE) - 1.0;
          const double y = ((static_cast<double>(texel / CUBE_SIDE) + 0.5) * 2.0 / CUBE_SIDE) - 1.0;
          const std::array<std::array<double, 3>, 6> ways = {{{1.0, -y, -x}, {-1.0, -y, x}, {x, 1.0, y}, {x, -1.0, -y}, {x, -y, 1.0}, {-x, -y, -1.0}}};
          const double long_way = std::sqrt((x * x) + (y * y) + 1.0);
          const Float4 light = light_along({ways[face][0] / long_way, ways[face][1] / long_way, ways[face][2] / long_way});
          std::ranges::transform(light, texels[texel].begin(), [](float value) { return DirectX::PackedVector::XMConvertFloatToHalf(value); });
        }
        fill(map->cube.Get(), texels.data(), 8, face);
      }
      map->importance = texture(MAP_SIDE, MAP_SIDE, DXGI_FORMAT_R32_FLOAT, 1, MAP_MIPS);
      map->chances.resize(size_t{MAP_SIDE} * MAP_SIDE);
      for (size_t texel = 0; texel < map->chances.size(); ++texel) {
        // rt_env.hlsli EnvDirection of its centre; its light's mean of luminance and average (rt_env_bake.hlsl ImportanceMain).
        const double x = ((static_cast<double>(texel % MAP_SIDE) + 0.5) * 2.0 / MAP_SIDE) - 1.0;
        const double y = ((static_cast<double>(texel / MAP_SIDE) + 0.5) * 2.0 / MAP_SIDE) - 1.0;
        const double past = 1.0 - std::abs(x) - std::abs(y);
        const double radius = 1.0 - std::abs(past);
        const double angle = ((radius > 0.0) ? ((std::abs(y) - std::abs(x)) / radius) + 1.0 : 0.0) * std::numbers::pi / 4.0;
        const double across = radius * std::sqrt(2.0 - (radius * radius));
        const Float4 light = light_along({turn * std::copysign(std::cos(angle) * across, x), std::copysign(std::sin(angle) * across, y), turn * std::copysign(1.0 - (radius * radius), past)});
        map->chances[texel] = 0.5f * (((0.2126f + (1.f / 3.f)) * light[0]) + ((0.7152f + (1.f / 3.f)) * light[1]) + ((0.0722f + (1.f / 3.f)) * light[2]));
      }
      std::vector<float> level = map->chances;
      for (uint32_t mip = 0; mip < MAP_MIPS; ++mip) {
        fill(map->importance.Get(), level.data(), 4, mip);
        const size_t side = MAP_SIDE >> (mip + 1);
        std::vector<float> next(side * side);
        for (size_t texel = 0; texel < next.size(); ++texel) {
          const size_t corner = ((texel / side) * 2 * (side * 2)) + ((texel % side) * 2);
          next[texel] = 0.25f * (level[corner] + level[corner + 1] + level[corner + (side * 2)] + level[corner + (side * 2) + 1]);
        }
        level = std::move(next);
      }
      map->record = default_buffer(&record, sizeof(record));
      return execute();
    };
    SkyMap bright_map;
    SkyMap turned_map;
    SkyMap look_map;
    SkyMap black_map;
    constexpr EnvFit BRIGHT = {.form = 2, .scale = 1.f, .base = {0.4f, 0.45f, 0.55f, 1.f}};
    CHECK(make_map(BRIGHT, 18.f, &bright_map));
    CHECK(make_map(BRIGHT, 18.f, &turned_map, -1.0));
    CHECK(make_map({.form = 1, .scale = 1.44f}, 0.f, &black_map));
    CHECK(make_map({.form = 1, .scale = 1.44f, .base = {0.4f, 0.45f, 0.55f, 1.f}, .linear_part = {{{}, {0.2f, 0.25f, 0.35f, 0.f}, {}}}}, 0.f, &look_map));

    SkyMap even_map;
    CHECK(make_map(BRIGHT, 0.f, &even_map));
    const auto make_smoke = [&](std::span<const tw_test::SmokeCard> cards) {
      return tw_test::MakeSmokeScene(
          device.Get(), list.Get(), triangles, cards, {0.f, 1.f, 0.f}, upload,
          [&](uint64_t size, bool structure) {
            return buffer(size, D3D12_HEAP_TYPE_DEFAULT, structure ? D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE : D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                          D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
          },
          execute);
    };
    // Over the torches, and to the rays' end nearly: a sky ray under their edge counts for less than a millionth of the ground's light. Both opacities are
    // exact in the words, and none has light of its own (a flame is not met).
    constexpr float SMOKE_EDGE = 9000.f;
    constexpr std::array<tw_test::SmokeCard, 2> SHEETS_OVER = {{{.middle = {0.f, 4.f, 0.f}, .side = {SMOKE_EDGE, 0.f, 0.f}, .up = {0.f, 0.f, SMOKE_EDGE}, .opacity = 0.625f, .own_light = 0.f},
                                                               {.middle = {0.f, 5.f, 0.f}, .side = {SMOKE_EDGE, 0.f, 0.f}, .up = {0.f, 0.f, SMOKE_EDGE}, .opacity = 0.25f, .own_light = 0.f}}};
    constexpr std::array<tw_test::SmokeCard, 1> SHEET_BESIDE = {{{.middle = {6.f, 0.f, 0.f}, .side = {0.f, SMOKE_EDGE, 0.f}, .up = {0.f, 0.f, SMOKE_EDGE}, .opacity = 0.625f, .own_light = 0.f}}};
    const tw_test::SmokeScene smoke_over = make_smoke(SHEETS_OVER);
    const tw_test::SmokeScene smoke_beside = make_smoke(SHEET_BESIDE);

    struct Arm {
      const char* name;
      uint32_t torches;
      ID3D12Resource* tlas;
      bool open = false;        // nothing in the sky's way: OpenSky is the truth of every flat pixel, else its rays are
      float reach = 1.0e4f;
      uint32_t every = 1;       // the sky in the memory each so many frames, which alone are measured
      uint32_t frames = 512;    // the measured ones
      bool learned = false;     // the cube by the scale learned, else by the game's
      bool comes = false;       // the body came 2 cm up since the last trace
      bool last_told = false;   // planted: each request says that the last one had the sky
      bool from_eye = false;    // the places from the eye, as the add-on sends them
      bool drawn = false;       // the draw gave the triangles' normals, this trace's and the last's
      bool cloth = false;       // cloth_surface, the sky open below it too, every second torch under it
      bool below = false;       // the light part of the sky is the one below; its truth is rays too
      bool turned = false;      // turned_surface; its truth is rays, so never `open`
      const SkyMap* map = nullptr;       // the sky's map, its tiles made each frame; none: the game's cube and the surface ray alone
      uint32_t map_every = 1;            // a try of it in each so many frames, by the surface ray alone in the others
      bool ray_alone = false;            // with it, but without a try of it
      const SkyMap* tiles_of = nullptr;  // planted: the tiles made of this one
      bool no_tiles = false;             // planted: the tiles never made
      bool alone = false;                // the sun down
      bool dark = false;        // dark_surface
      bool sun_below = false;   // the sun under the cloth, DI_SUN_SHEETS
      const tw_test::SmokeScene* smoke = nullptr;
      double through = 1.0;     // what the smoke leaves of the sky's light
      bool level = false;       // on level ground alone
      bool shares = false;      // shiny_surface, the shading with LOBE_SHARES, the first two torches real
    };
    enum Class : size_t { GROUND, WALL, CARDS, SKIN, PLAIN, CLASSES };
    constexpr std::array<const char*, CLASSES> CLASS_NAMES = {"ground", "by the wall", "under the cards", "skin", "without a memory"};
    struct Found {
      std::array<uint32_t, CLASSES> pixels = {};
      std::array<double, CLASSES> mean = {};   // the frames' sky over the exact one
      std::array<double, CLASSES> error = {};
      std::array<double, CLASSES> noise = {};  // a frame's deviation over the class's exact sky
      std::array<double, CLASSES> rest = {};   // the sun's and the torches' light over the exact one
      std::array<double, CLASSES> rest_error = {};
      uint32_t stray = 0;  // sky where nothing stands
      uint32_t marks = 0;  // di_sky's mark not as it must be
    };
    constexpr uint32_t STEP = 4;  // of the pixels measured, each way
    constexpr uint32_t MOST_FRAMES = 8192;
    constexpr size_t TILES = 4;  // the tiles' pass in `Kernels`, behind the memory's four
    using Kernels = std::array<Shader, 5>;
    const Kernels ours = {shipped[0], shipped[1], shipped[2], shipped[3], Shader{.file = L"rt_sky_tiles.hlsl", .defines = {}}};
    const auto bind_map = [](const SkyMap& map, std::map<std::string, Bound>* bound) {
      (*bound)["env_map"] = {map.cube.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      (*bound)["env_importance"] = {.resource = map.importance.Get(), .format = DXGI_FORMAT_R32_FLOAT, .mips = MAP_MIPS};
      (*bound)["env_fit"] = {map.record.Get(), DXGI_FORMAT_UNKNOWN, 1, sizeof(EnvFit)};
    };
    const auto measure = [&](const Arm& arm, const Kernels& shaders, Found* found) {
      const uint32_t block_frames = arm.frames / BLOCKS;
      const uint32_t first_frame = SETTLE + arm.every;
      const uint32_t columns = WIDTH / STEP;
      const uint32_t measured = columns * (HEIGHT / STEP);
      const Shader sums_build = {.file = L"..\\..\\..\\..\\test\\tw_rt_di\\di_probe.hlsl",
                                 .defines = {L"PATH_DI", L"PROBE_SKY", L"SKY_POINTS=32", L"BLOCK_FRAMES=" + std::to_wstring(block_frames), L"EVERY=" + std::to_wstring(arm.every),
                                             L"FIRST_FRAME=" + std::to_wstring(first_frame), L"STEP=" + std::to_wstring(STEP), (arm.shares ? L"LOBE_SHARES" : L"NO_SHARES")}};
      light_size = (arm.shares ? 0.01f : 0.f);
      kinds = kept_kinds_of_lights;
      if (arm.shares) kinds[0] = twattila::dlaa_bridge::RT_LIGHT_REAL | (uint32_t{twattila::dlaa_bridge::RT_LIGHT_REAL} << 8);
      day[0][3] = (arm.alone ? 0.f : 1.f);
      scene_tlas = arm.tlas;
      const std::array<Float4, 4>& camera_rows = arm.from_eye ? FROM_EYE : LOOKING_DOWN;
      fill(positions_texture.Get(), (arm.from_eye ? placed_from_eye : placed).data(), 16);
      fill(last_positions_texture.Get(), (arm.comes ? came : (arm.from_eye ? placed_from_eye : placed)).data(), 16);
      low_day[0][3] = day[0][3];
      fill(sun_texture.Get(), (arm.shares ? low_day : (arm.from_eye ? day_from_eye : (arm.below ? day_from_below : (arm.sun_below ? night : day)))).data(), 16);
      const auto* drawn = &kinds_of_surface;
      if (arm.turned) {
        drawn = &turned_surface;
      } else if (arm.cloth) {
        drawn = &cloth_surface;
      } else if (arm.dark) {
        drawn = &dark_surface;
      } else if (arm.drawn) {
        drawn = &kinds_behind;
      } else if (arm.shares) {
        drawn = &shiny_surface;
      }
      fill(surface_texture.Get(), drawn->data(), 16);
      fill(previous_surface_texture.Get(), drawn->data(), 16);
      for (uint32_t light = 0; light < 29; ++light) lights[light][1] = (arm.cloth && (light & 1) != 0) ? -1.6f : 1.6f;
      for (auto& tile_list : tile_lists) {
        tile_list.resize(arm.torches);
        std::iota(tile_list.begin(), tile_list.end(), 0u);
      }
      std::vector<uint32_t> mask;
      std::vector<std::array<uint32_t, 4>> members;
      mask_and_members(false, &mask, &members);
      fill(mask_texture.Get(), mask.data(), 4);
      fill(members_texture.Get(), members.data(), 16);
      const std::vector<Float4> zeros(size_t{measured} * BLOCKS * 2);
      const ComPtr<ID3D12Resource> output = default_buffer(zeros.data(), zeros.size() * sizeof(Float4));
      const std::array<Float4, 4> no_sun = {};
      const ComPtr<ID3D12Resource> last_sun = default_buffer(no_sun.data(), sizeof(no_sun));
      std::map<std::string, Bound> bound = di_bound();
      bound["sun_share"] = {share.Get(), DXGI_FORMAT_R16G16_FLOAT};
      bound["visibility"] = {seen_texture.Get(), DXGI_FORMAT_R8_UNORM};
      bound["di_sun_origin[0]"] = {starts[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_sun_origin[1]"] = {starts[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_last_sun"] = {last_sun.Get(), DXGI_FORMAT_UNKNOWN, 4, sizeof(Float4)};
      bound["di_sky"] = {sky_texture.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["light_kept"] = {light_kept.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, static_cast<UINT>(learned.size())};
      if (arm.drawn) {
        bound["geo_normals"] = {drawn_faces.Get(), DXGI_FORMAT_R32_UINT};
        bound["previous_geo_normals"] = {last_drawn_faces.Get(), DXGI_FORMAT_R32_UINT};
      }
      bound["probe_out"] = {output.Get(), DXGI_FORMAT_UNKNOWN, measured * BLOCKS * 2, sizeof(Float4)};
      const std::vector<uint32_t> no_picks(size_t{SKY_PICKS} * 2 * 2);
      const ComPtr<ID3D12Resource> picks = default_buffer(no_picks.data(), no_picks.size() * sizeof(uint32_t));
      bound["regir_cells"] = {picks.Get(), DXGI_FORMAT_R32G32_UINT, SKY_PICKS * 2};
      if (arm.map != nullptr) bind_map(*arm.map, &bound);
      if (arm.shares) bound["reflect_lobe_weight"] = {lobe_table.Get(), DXGI_FORMAT_R16G16_UNORM};
      if (arm.smoke != nullptr) {
        const auto words = [](ID3D12Resource* resource) { return static_cast<UINT>(resource->GetDesc().Width / 4); };
        bound["records"] = {arm.smoke->records.Get(), DXGI_FORMAT_R32G32B32A32_UINT, 2};
        bound["uv_pool"] = {arm.smoke->uv_pool.Get(), DXGI_FORMAT_R32_UINT, words(arm.smoke->uv_pool.Get())};
        bound["position_pool"] = {arm.smoke->position_pool.Get(), DXGI_FORMAT_UNKNOWN, words(arm.smoke->position_pool.Get())};
        smoke_tlas = arm.smoke->tlas.Get();
      }
      std::array<Pass, 5> steps;
      for (size_t step = 0; step < steps.size(); ++step) {
        Shader build = ((step < TILES) ? shaders[step] : sums_build);
        if (arm.shares && step + 1 == TILES) build.defines.emplace_back(L"LOBE_SHARES");
        if (!make_pass(build, &steps[step])) return false;
        bind_pass(&steps[step], bound);
      }
      Pass tiles;
      if (arm.map != nullptr) {
        if (!make_pass(shaders[TILES], &tiles)) return false;
        if (arm.tiles_of != nullptr) bind_map(*arm.tiles_of, &bound);
        bind_pass(&tiles, bound);
      }
      smoke_tlas = nullptr;
      light_total = arm.torches;
      std::vector<uint32_t> last_place(arm.torches);
      std::iota(last_place.begin(), last_place.end(), 0u);
      whole = list_of_b4();
      whole.resize(arm.torches);
      listed_first = 0;
      write_list(whole, last_place);
      listed_first = LISTED_ROOM;
      listed_last = arm.torches;
      write_list(whole, last_place);
      const auto has_sky = [&](uint32_t frame) { return frame > 0 && (arm.every == 1 || (frame > SETTLE && (frame - SETTLE) % arm.every == 0)); };
      bool ran = true;
      for (uint32_t frame = 1; ran && frame <= (tw_test::TranslatesAhead() ? 1u : SETTLE + (arm.every * arm.frames)); ++frame) {
        const bool sky_here = has_sky(frame);
        const DiPreset set = (arm.torches == 0) ? FULLSAMPLE_ULTRA : FULLSAMPLE_UNBIASED;
        const bool map_here = arm.map != nullptr && !arm.ray_alone && frame % arm.map_every == 0;
        const DiPreset sky_set = (map_here ? set : SurfaceRayAlone(set));
        const RTXDI_Parameters settings = MakeDiParameters(sky_here ? sky_set : WithoutSky(set), HISTORY_R, 0,
                                                           {.reservoirs = layout, .arrays = arrays(), .permutation_random = frame * 2654435761u});
        const uint32_t di_flags = DI_SUN | ((frame == 1) ? 0u : DI_HISTORY) | (sky_here ? DI_SKY : 0u) | ((has_sky(frame - 1) || arm.last_told) ? DI_SKY_LAST : 0u) | ((arm.smoke != nullptr) ? DI_SMOKE : 0u) | (arm.shares ? DI_NVIDIA_SHINE : 0u)
                                  | (arm.sun_below ? DI_SUN_SHEETS : 0u);
        if (map_here && !arm.no_tiles) {
          set_constants(&tiles, frame, di_flags, RECONSTRUCTED);
          ran = dispatch(&tiles, 1024 / 256, 128);
        }
        for (Pass& step : steps) {
          set_constants(&step, frame, di_flags, RECONSTRUCTED);
          set_bytes(&step, "Lights", "di_settings", &settings, sizeof(settings));
          set_bytes(&step, "Settings", "sun_cone", &SUN_CONE, sizeof(SUN_CONE));
          set_uint(&step, "Paths", "path_flags", AMBIENT | (arm.learned ? 0u : GAME_SCALE) | ((frame % 2 == 0) ? PARITY : 0u));
          set_bytes(&step, "Paths", "sky_range", &arm.reach, sizeof(arm.reach));
          set_bytes(&step, "Paths", "view_projection", camera_rows.data(), sizeof(camera_rows));
          set_bytes(&step, "Paths", "previous_view_projection", camera_rows.data(), sizeof(camera_rows));
        }
        for (size_t step = 0; ran && step < steps.size(); ++step) {
          if (step + 1 < steps.size()) {
            ran = dispatch(&steps[step]);
          } else if (frame > SETTLE && sky_here) {
            ran = dispatch(&steps[step], (columns + 7) / 8, ((HEIGHT / STEP) + 7) / 8);
          }
        }
        last_array = arrays().shadingInputBufferIndex;
        listed_first = LISTED_ROOM - listed_first;
      }
      last_array = 0;
      listed_first = 0;
      light_total = LIGHTS;
      whole.clear();
      staging.clear();
      if (!ran) return false;
      std::vector<Float4> sums(zeros.size());
      const std::vector<uint8_t> bytes = read_buffer(output.Get(), 0, zeros.size() * sizeof(Float4));
      std::memcpy(sums.data(), bytes.data(), bytes.size());
      day[0][3] = 1.f;
      std::array<std::array<double, BLOCKS>, CLASSES> skies = {};
      std::array<std::array<double, BLOCKS>, CLASSES> rests = {};
      std::array<double, CLASSES> exact = {};
      std::array<double, CLASSES> exact_rest = {};
      for (uint32_t pixel = 0; pixel < measured; ++pixel) {
        const uint32_t row = ((pixel / columns) * STEP) + (STEP / 2);
        const float x = static_cast<float>(((pixel % columns) * STEP) + (STEP / 2)) * SPACING;
        const Float4& truth = sums[(size_t{pixel} * 2) + 1];
        const bool ground = row < SKIN_ROWS;
        const Class kind = (row >= PLAIN_ROWS) ? PLAIN : (!ground ? SKIN : ((x >= WALL_FROM) ? WALL : ((x >= 1.4f && x < 2.2f) ? CARDS : GROUND)));
        found->marks += (truth[3] == ((arm.shares && row >= SKY_ROWS && kind != PLAIN) ? 1.f : 0.f)) ? 0 : 1;
        double sum = 0.0;
        double squares = 0.0;
        for (uint32_t block = 0; block < BLOCKS; ++block) {
          const Float4& now = sums[((size_t{block} * measured) + pixel) * 2];
          sum += now[0];
          squares += now[1];
          if (row < SKY_ROWS) continue;
          skies[kind][block] += double{now[0]} / block_frames;
          rests[kind][block] += double{now[2]} / block_frames;
        }
        if (row < SKY_ROWS) {
          found->stray += (sum == 0.0) ? 0 : 1;
          continue;
        }
        ++found->pixels[kind];
        const double through = arm.cloth ? double{truth[2]} : 0.0;
        double left = arm.through;
        if (arm.shares && kind != PLAIN) {
          const auto [before, behind] = shine_leaves((size_t{row} * WIDTH) + ((size_t{pixel} % columns) * STEP) + (STEP / 2));
          const double passes = ((shiny_surface[(size_t{row} * WIDTH) + ((size_t{pixel} % columns) * STEP) + (STEP / 2)][3] & 0x100u) != 0) ? double{truth[2]} : 0.0;  // cloth's alone
          left = ((1.0 - passes) * before) + (passes * behind);
        }
        exact[kind] += left * ((arm.open && kind < SKIN) ? ((1.0 - through) * open_sky) + (through * open_to(6)) : double{truth[0]});
        exact_rest[kind] += truth[1];
        found->noise[kind] += std::sqrt(std::max((squares / arm.frames) - ((sum / arm.frames) * (sum / arm.frames)), 0.0));
      }
      const auto mean_of = [](const std::array<double, BLOCKS>& blocks, double exact_light, double* mean, double* error) {
        // Where no such light is: any at all is far off, none is right.
        if (exact_light == 0.0 && std::ranges::all_of(blocks, [](double block) { return block == 0.0; })) {
          *mean = 1.0;
          return;
        }
        const double over = std::max(exact_light, 1e-6);
        for (const double block : blocks) *mean += block / over / BLOCKS;
        double deviation = 0.0;
        for (const double block : blocks) deviation += ((block / over) - *mean) * ((block / over) - *mean) / (BLOCKS - 1);
        *error = std::sqrt(deviation / BLOCKS);
      };
      for (size_t kind = 0; kind < CLASSES; ++kind) {
        mean_of(skies[kind], exact[kind], &found->mean[kind], &found->error[kind]);
        mean_of(rests[kind], exact_rest[kind], &found->rest[kind], &found->rest_error[kind]);
        found->noise[kind] /= std::max(exact[kind], 1e-6);
      }
      return true;
    };
    const auto off = [](double mean, double error) { return !(std::abs(mean - 1.0) <= BAR && 3.0 * error <= BAR); };
    const auto say = [&](const Found& found) {
      std::string line;
      for (size_t kind = 0; kind < CLASSES; ++kind) {
        line += std::format("; {} ({} px) {:.5f} (standard error {:.5f}), noise {:.3f}", CLASS_NAMES[kind], found.pixels[kind], found.mean[kind], found.error[kind], found.noise[kind]);
        if (kind < PLAIN) line += std::format(", the rest {:.5f} ({:.5f})", found.rest[kind], found.rest_error[kind]);
      }
      return line + std::format("; sky where nothing stands {}, wrong marks {}", found.stray, found.marks);
    };
    ID3D12Resource* const open_floor = floor_scene.tlas.Get();
    ID3D12Resource* const shaded = shade_scene.tlas.Get();
    enum ArmName : size_t { OPEN_FLOOR, WALLS, WALLS_3, WALLS_29, FAR_AWAY, COMES_AND_GOES, COMES_UP, LOW_CARDS, CLOTH, CLOTH_COMES, CLOTH_TURNED, CLOTH_LOW_CARDS, CLOTH_LIT_BELOW, DRAWN, CLOTH_DRAWN, BRIGHT_MAP, BRIGHT_RAY, LOOK_MAP, MAP_COMES, CLOTH_MAP, SKY_ALONE, RAY_ALONE, BLACK_MAP, DARK_GROUND, CLOTH_SUN_BELOW, SMOKE_OVER, SMOKE_BESIDE, SHARES, ARMS };
    const std::array<Arm, ARMS> arms = {{
        {.name = "an open floor, 29 torches, the learned scale", .torches = 29, .tlas = open_floor, .open = true, .learned = true},
        {.name = "a wall and cards, no torch", .torches = 0, .tlas = shaded},
        {.name = "a wall and cards, 3 torches, the learned scale", .torches = 3, .tlas = shaded, .learned = true},
        {.name = "a wall and cards, 29 torches", .torches = 29, .tlas = shaded},
        {.name = "a roof behind the sky's reach, no torch", .torches = 0, .tlas = roof_scene.tlas.Get(), .open = true, .reach = SHORT_REACH},
        {.name = "8 frames without the sky, one with it", .torches = 0, .tlas = open_floor, .open = true, .every = 9, .frames = 128},
        {.name = "a body that comes toward the sky, no torch", .torches = 0, .tlas = open_floor, .open = true, .comes = true},
        {.name = "cards just over the floor, places from the eye, no torch", .torches = 0, .tlas = eye_scene.tlas.Get(), .from_eye = true},
        {.name = "cloth, 29 torches on its two sides", .torches = 29, .tlas = open_floor, .open = true, .cloth = true},
        {.name = "cloth that comes toward the sky, no torch", .torches = 0, .tlas = open_floor, .open = true, .comes = true, .cloth = true},
        {.name = "cloth whose normal points away from the camera, no torch", .torches = 0, .tlas = open_floor, .cloth = true, .turned = true},
        {.name = "cloth between low cards, places from the eye, no torch", .torches = 0, .tlas = eye_cloth_scene.tlas.Get(), .from_eye = true, .cloth = true},
        {.name = "cloth with the light sky below, no torch", .torches = 0, .tlas = open_floor, .cloth = true, .below = true},
        {.name = "cards just over the floor by the drawn triangles, no torch", .torches = 0, .tlas = eye_scene.tlas.Get(), .from_eye = true, .drawn = true},
        {.name = "cloth by its drawn triangles, 29 torches on its two sides", .torches = 29, .tlas = open_floor, .open = true, .cloth = true, .drawn = true},
        {.name = "the sky's map, bright on one side, 3 torches", .torches = 3, .tlas = shaded, .map = &bright_map},
        {.name = "the same map by the surface ray alone", .torches = 3, .tlas = shaded, .map = &bright_map, .ray_alone = true},
        {.name = "the sky's map in the Game's Look, no torch", .torches = 0, .tlas = shaded, .map = &look_map},
        {.name = "the bright map in every second frame, 3 torches", .torches = 3, .tlas = shaded, .map = &bright_map, .map_every = 2},
        {.name = "cloth under the bright map, 3 torches on its two sides", .torches = 3, .tlas = open_floor, .cloth = true, .map = &bright_map},
        {.name = "the bright map and no other light", .torches = 0, .tlas = open_floor, .map = &bright_map, .alone = true},
        {.name = "the bright map and no other light, by the surface ray alone", .torches = 0, .tlas = open_floor, .map = &bright_map, .ray_alone = true, .alone = true},
        {.name = "a black map, 3 torches", .torches = 3, .tlas = shaded, .map = &black_map},
        {.name = "dark ground, a wall and cards, 3 torches", .torches = 3, .tlas = shaded, .dark = true},
        {.name = "cloth, 3 torches on its two sides, the sun under it", .torches = 3, .tlas = open_floor, .open = true, .cloth = true, .sun_below = true},
        {.name = "two sheets of smoke over all, 3 torches", .torches = 3, .tlas = open_floor, .open = true, .smoke = &smoke_over, .through = (1.0 - 0.625) * (1.0 - 0.25)},
        {.name = "a sheet of smoke beside the picture, under a sky alike all round, 3 torches", .torches = 3, .tlas = open_floor, .map = &even_map, .smoke = &smoke_beside,
         .through = 1.0 - (0.625 / 2.0), .level = true},
        {.name = "what the shine leaves, two real torches and one of the game's look", .torches = 3, .tlas = open_floor, .map = &even_map, .alone = true, .shares = true},
    }};
    std::array<Found, ARMS> right;
    bool part41 = true;
    const auto part_of = [](const Arm& arm) { return arm.shares ? 47 : ((arm.smoke != nullptr) ? 46 : 41); };
    const int one_part = (only == "46") ? 46 : ((only == "47") ? 47 : 0);  // 0: all of them
    // Skin leans in the other parts' pictures: its rest has no exact number there.
    const auto rest_told = [](const Arm& arm, size_t kind) { return kind < SKIN || (arm.shares && kind == SKIN); };
    for (size_t arm = 0; arm < ARMS; ++arm) {
      if (one_part != 0 && part_of(arms[arm]) != one_part) continue;
      Found& now = right[arm];
      // As many frames as three standard errors within the bar need, half as many again (16 blocks know their own error to a fifth): the errors
      // alone decide, never the means.
      Arm asked = arms[arm];
      while (true) {
        now = {};
        CHECK(measure(asked, ours, &now));
        double widest = std::ranges::max(now.error);
        for (size_t kind = 0; kind < PLAIN; ++kind) widest = std::max(widest, rest_told(asked, kind) ? now.rest_error[kind] : 0.0);
        const double over = 3.0 * widest / BAR;
        if (tw_test::TranslatesAhead() || !(over > 1.0) || asked.frames >= MOST_FRAMES) break;  // no card, or a NaN: no error to go by
        asked.frames = std::min(MOST_FRAMES, (static_cast<uint32_t>(asked.frames * over * over * 1.5 / BLOCKS) + 1) * BLOCKS);
      }
      bool passed = now.stray == 0 && now.marks == 0 && (arm != BLACK_MAP || std::ranges::max(now.noise) == 0.0);
      for (size_t kind = 0; kind < CLASSES; ++kind) {
        if (arms[arm].level && kind >= SKIN) continue;
        passed = passed && now.pixels[kind] >= 300 && !off(now.mean[kind], now.error[kind]) && (!rest_told(arms[arm], kind) || !off(now.rest[kind], now.rest_error[kind]));
      }
      part41 = part41 && passed;
      std::printf("%s %d %s, %u frames%s\n", passed ? "PASS" : "FAIL", part_of(arms[arm]), arms[arm].name, asked.frames, say(now).c_str());
    }
    if (one_part == 0) {
      const bool calmer = right[BRIGHT_MAP].noise[GROUND] < right[BRIGHT_RAY].noise[GROUND];
      part41 = part41 && calmer;
      std::printf("%s 41 a frame's noise under the bright map on open ground: %.3f with the map's own try, %.3f by the surface ray alone (must be more)\n", calmer ? "PASS" : "FAIL",
                  right[BRIGHT_MAP].noise[GROUND], right[BRIGHT_RAY].noise[GROUND]);
    }
    // One pick serves the sun, the torches and the sky, and whom it takes makes most of that noise: the map's own try shows under a sky alone.
    const auto calm = [&right](const Found& now) { return now.noise[GROUND] <= 0.75 * right[RAY_ALONE].noise[GROUND]; };
    if (one_part == 0) {
      part41 = part41 && calm(right[SKY_ALONE]);
      std::printf("%s 41 the same with no other light: %.3f with the map's own try, %.3f by the surface ray alone (at most 0.75 of it)\n", calm(right[SKY_ALONE]) ? "PASS" : "FAIL",
                  right[SKY_ALONE].noise[GROUND], right[RAY_ALONE].noise[GROUND]);
    }
    constexpr uint32_t UNTOUCHED = 0xA5A5A5A5u;
    // A frame's tiles between two parts as long as theirs, two words a slot.
    const auto draw_tiles = [&](const Shader& shader, const SkyMap& made_of, uint32_t frame, std::vector<uint32_t>* after) {
      after->assign(size_t{SKY_PICKS} * 3 * 2, UNTOUCHED);
      const ComPtr<ID3D12Resource> picks = default_buffer(after->data(), after->size() * sizeof(uint32_t));
      std::map<std::string, Bound> bound = {{"regir_cells", {picks.Get(), DXGI_FORMAT_R32G32_UINT, SKY_PICKS * 3}}};
      bind_map(made_of, &bound);
      Pass tiles;
      if (!make_pass(shader, &tiles)) return false;
      bind_pass(&tiles, bound);
      set_constants(&tiles, frame, 0, RECONSTRUCTED);
      if (!dispatch(&tiles, 1024 / 256, 128)) return false;
      const std::vector<uint8_t> bytes = read_buffer(picks.Get(), 0, after->size() * sizeof(uint32_t));
      std::memcpy(after->data(), bytes.data(), bytes.size());
      return true;
    };
    // The tiles by themselves; then, planted, another map's judged by this one's chances.
    for (const SkyMap* const made_of : {&bright_map, &look_map}) {
      if (one_part != 0) break;
      constexpr uint32_t BLOCK = 32;
      std::vector<uint32_t> after;
      CHECK(draw_tiles(ours[TILES], *made_of, 1, &after));
      const double total = std::accumulate(bright_map.chances.begin(), bright_map.chances.end(), 0.0);
      std::vector<double> expected(size_t{MAP_SIDE / BLOCK} * (MAP_SIDE / BLOCK));
      std::vector<double> picked(expected.size());
      for (size_t texel = 0; texel < bright_map.chances.size(); ++texel) {
        expected[((texel / MAP_SIDE / BLOCK) * (MAP_SIDE / BLOCK)) + (texel % MAP_SIDE / BLOCK)] += SKY_PICKS * bright_map.chances[texel] / total;
      }
      size_t outside = 0;
      size_t wrong = 0;
      for (size_t slot = 0; slot < size_t{SKY_PICKS} * 3; ++slot) {
        const uint32_t place = after[slot * 2];
        const uint32_t number = after[(slot * 2) + 1];
        if (slot < SKY_PICKS || slot >= size_t{SKY_PICKS} * 2) {
          outside += (place == UNTOUCHED && number == UNTOUCHED) ? 0 : 1;
          continue;
        }
        // A place kept in 16 bits, rounded down, may lie in the texel before the picked one.
        const auto texel_at = [](uint32_t part, uint32_t up) { return std::min(((part + up) * MAP_SIDE) / 65535u, MAP_SIDE - 1); };
        bool found = false;
        for (uint32_t corner = 0; corner < 4 && !found; ++corner) {
          const uint32_t x = texel_at(place & 0xFFFFu, corner & 1);
          const uint32_t y = texel_at(place >> 16, corner >> 1);
          found = std::abs((std::bit_cast<float>(number) * bright_map.chances[(size_t{y} * MAP_SIDE) + x] / total) - 1.0) <= 1e-3;
          if (found) picked[((y / BLOCK) * (MAP_SIDE / BLOCK)) + (x / BLOCK)] += 1.0;
        }
        wrong += found ? 0 : 1;
      }
      double chi_square = 0.0;
      for (size_t block = 0; block < expected.size(); ++block) chi_square += (picked[block] - expected[block]) * (picked[block] - expected[block]) / expected[block];
      const double freedom = static_cast<double>(expected.size()) - 1.0;
      const double z = (chi_square - freedom) / std::sqrt(2.0 * freedom);
      const double least = std::ranges::min(expected);
      const bool drawn = outside == 0 && wrong == 0 && least >= 5.0 && std::abs(z) <= 4.0;
      const bool passed = drawn == (made_of == &bright_map);
      part41 = part41 && passed;
      std::printf("%s 41 the sky's tiles%s: %u picks, %zu without one over their texel's share, z %.2f over %zu blocks (the least expects %.1f), %zu words beside them written\n",
                  passed ? "PASS" : "FAIL", made_of == &bright_map ? "" : ", mutant (made of another map; must fail)", SKY_PICKS, wrong, z, expected.size(), least, outside);
    }
    // Two frames' tiles, slot by slot.
    for (const bool planted : {false, true}) {
      if (one_part != 0) break;
      const Shader shader = (planted ? with_mutant(ours[TILES], L"rt_sky_tiles.hlsl", "uint4(id.xy, frame,", "uint4(id.xy, 1u,") : ours[TILES]);
      std::array<std::vector<uint32_t>, 2> drawn;
      CHECK(draw_tiles(shader, bright_map, 1, &drawn[0]));
      CHECK(draw_tiles(shader, bright_map, 2, &drawn[1]));
      uint32_t shared = 0;
      for (size_t slot = SKY_PICKS; slot < size_t{SKY_PICKS} * 2; ++slot) shared += (drawn[0][slot * 2] == drawn[1][slot * 2]) ? 1 : 0;
      const bool passed = (shared * 100 < SKY_PICKS) != planted;
      part41 = part41 && passed;
      std::printf("%s 41 the sky's tiles of two frames%s: %u of %u picks the same (under 1 %%)\n", passed ? "PASS" : "FAIL",
                  planted ? ", mutant (the frame left out of their random numbers; must fail)" : "", shared, SKY_PICKS);
    }
    constexpr size_t EVERY_PASS = 5;
    constexpr size_t NO_PASS = 6;
    struct Fault {
      const char* name;
      ArmName arm;
      size_t pass;  // `ours`' one, EVERY_PASS, NO_PASS: the arm's own
      const wchar_t* file = nullptr;
      const char* from = nullptr;
      const char* to = nullptr;
      const char* by = " ";  // what must be among those that catch it
      void (*plant)(Arm* arm) = nullptr;
    };
    constexpr const char* JOINED = "RTXDI_CombineDIReservoirs(joined, sky_pick, RTXDI_GetNextRandom(rng), sky_pick.targetPdf);";
    constexpr const char* MAP_JOINED = "RTXDI_CombineDIReservoirs(joined, map_pick, RTXDI_GetNextRandom(rng), map_pick.targetPdf);";
    static const SkyMap* const other_map = &look_map;
    static const SkyMap* const turned = &turned_map;
    constexpr const char* SMOKE_BEFORE_SKY = "arriving *= SmokeAlong(start, direction, ";
    constexpr const char* SKY_SHARE = "arriving *= DiMatteLeft(pixel, surface, direction, false);";
    constexpr const char* TORCH_SHARE = "matte *= DiMatteLeft(id.xy, surface, normalize(light_sample.position - surface.position), true);";
    constexpr const char* SKY_MARK = "in_memory ? 1.f : 0.f);";
    constexpr const char* GAME_LAMP = "light = DiLight(surface.texel, surface.position, torch, light_sample.position) * reaching;";
    const std::array<Fault, 48> FAULTS = {{
        {"the sky joined twice", WALLS, 0, L"rt_di_initial.hlsli", JOINED,
         "RTXDI_CombineDIReservoirs(joined, sky_pick, RTXDI_GetNextRandom(rng), sky_pick.targetPdf); RTXDI_CombineDIReservoirs(joined, sky_pick, 0.5f, sky_pick.targetPdf);"},
        {"its index the sun's", WALLS, 0, L"rt_di_initial.hlsli", "sky_alone.environmentLightParams.lightIndex = SKY_LIGHT;", "sky_alone.environmentLightParams.lightIndex = SUN_LIGHT;"},
        {.name = "the last request always told to have had it", .arm = COMES_AND_GOES, .pass = NO_PASS, .plant = [](Arm* arm) { arm->last_told = true; }},
        {"the exact ray without the reach", FAR_AWAY, 3, L"rt_di_shade.hlsl", "SURFACE_OCCLUDED_FROM(start, direction, t_min, sky_range)", "SURFACE_OCCLUDED_FROM(start, direction, t_min, 1.0e4f)"},
        {"the memory's rays without the reach", FAR_AWAY, EVERY_PASS, BRIDGE, "light_sample.position = DiStartToward(surface, light_sample.direction, true) + light_sample.direction * sky_range;",
         "light_sample.position = DiStartToward(surface, light_sample.direction, true) + light_sample.direction * 1.0e4f;"},
        {"the sky from as far off as the torches", LOW_CARDS, EVERY_PASS, L"rt_di_surface.hlsli", "step_off = PlacesFromEye() ? QuarterPixel(position.xyz) : (Planar(", "step_off = (Planar("},
        {"its history not counted as moved", COMES_UP, 1, BRIDGE, "light_sample.direction = EnvDirection(uv);", "light_sample.direction = EnvDirection(uv); light_sample.moved = false;"},
        {"the receiver's cosine left out", WALLS, EVERY_PASS, BRIDGE, "* RAB_SurfaceEvaluateBrdfPdf(surface, direction);", "* (1.f / 3.14159265f);"},
        {"a wrong density in the target", WALLS, EVERY_PASS, BRIDGE, "/ light_sample.solid_angle_pdf;", "/ (4.f * light_sample.solid_angle_pdf);"},
        {"a wrong density in the target, on cloth under the map", CLOTH_MAP, EVERY_PASS, BRIDGE, "/ light_sample.solid_angle_pdf;", "/ (4.f * light_sample.solid_angle_pdf);"},
        {"the own ray without the receiver's scale", WALLS, 3, L"rt_di_shade.hlsl", "SkyLight(direction, KeptShade(), 0.f) * SkyCalibration(normal)", "SkyLight(direction, KeptShade(), 0.f)"},
        {"the own ray about the depth's normal", WALLS, 3, L"rt_di_shade.hlsl", "? normalize(drawn_normal) : SurfaceNormal(int2(pixel), position);", "? SurfaceNormal(int2(pixel), position) : SurfaceNormal(int2(pixel), position);"},
        {"the torches' front whole on cloth", CLOTH, EVERY_PASS, L"rt_di_surface.hlsli", "0.f, LightSurfaceThrough(texel)", "0.f, 0.f"},
        {"last frame's ray from behind cloth started in front", CLOTH_LIT_BELOW, 1, BRIDGE, "DiVisible(last_place ? DiStart(previous, light_sample)", "DiVisible(last_place ? previous.origin"},
        {"the drawn sky ray from the front of cloth", CLOTH, 0, BRIDGE, "di_drawn_start = DiStartToward(surface, direction, true);", "di_drawn_start = surface.sky_origin;"},
        {"the draw from behind cloth refused", CLOTH, 0, BRIDGE, "return behind || dot(", "return dot("},
        {"the start by the light's side alone", CLOTH_TURNED, EVERY_PASS, BRIDGE, "if (side * dot(surface.normal, start - surface.position) >= 0.f) return start;", "if (side >= 0.f) return start;"},
        {"the sky behind cloth from as far off as the torches", CLOTH_LOW_CARDS, EVERY_PASS, BRIDGE, "(sky ? distance(start, surface.position) : SurfaceOffset(surface.depth))", "SurfaceOffset(surface.depth)"},
        {"cloth without a memory: the front's sky, whole", CLOTH, 3, L"rt_di_shade.hlsl", "< surface.transmittance) normal", "< 0.f) normal"},
        {"a drawn place kept as a 1", DRAWN, 0, L"rt_di_initial.hlsl", "at_place ? -position.w : (", "at_place ? 1.f : ("},
        {"the sheet seen from behind as it is", DRAWN, 3, L"rt_di_shade.hlsl", "if (!surface.face.plant) normal = NrdNormal(", "if (false) normal = NrdNormal("},
        {"a solid's rule on cloth", CLOTH_DRAWN, EVERY_PASS, L"rt_scene.hlsli", "if (through > 0.f && dot(normal, direction) < 0.f) face.normal = -face.normal;", ""},
        {"a whole sphere's density in the sample", BRIGHT_MAP, EVERY_PASS, BRIDGE, "light_sample.solid_angle_pdf = SKY_TEXEL_DENSITY;", "light_sample.solid_angle_pdf = 0.0795774715f;"},
        {"a whole sphere's density in the frames without the map's try", MAP_COMES, EVERY_PASS, BRIDGE, "light_sample.solid_angle_pdf = SKY_TEXEL_DENSITY;",
         "light_sample.solid_angle_pdf = (di_settings.initialSamplingParams.environmentMapImportanceSampling != 0u) ? SKY_TEXEL_DENSITY : 0.0795774715f;"},
        {"the map's chance 1 for the surface ray", BRIGHT_MAP, 0, BRIDGE, "EnvPdf(direction) / SKY_TEXEL_DENSITY : 1.f", "1.f : 1.f"},
        {"the map's pick joined twice", BRIGHT_MAP, 0, L"rt_di_initial.hlsli", MAP_JOINED,
         "RTXDI_CombineDIReservoirs(joined, map_pick, RTXDI_GetNextRandom(rng), map_pick.targetPdf); RTXDI_CombineDIReservoirs(joined, map_pick, 0.5f, map_pick.targetPdf);"},
        {"the map's pick not joined", BRIGHT_MAP, 0, L"rt_di_initial.hlsli", MAP_JOINED, ""},
        {"its tiles read from the torches' part", BRIGHT_MAP, 0, L"rt_di_initial.hlsli", "SkyTiles(), candidate);", "RegirLightTiles(), candidate);"},
        {.name = "its tiles never made", .arm = BRIGHT_MAP, .pass = NO_PASS, .plant = [](Arm* arm) { arm->no_tiles = true; }},
        {.name = "its tiles made of another map", .arm = BRIGHT_MAP, .pass = NO_PASS, .plant = [](Arm* arm) { arm->tiles_of = other_map; }},
        {"the importance's MIPs left out of the tiles' walk", BRIGHT_MAP, TILES, L"PresamplingFunctions.hlsli",
         "int lastMipLevel = max(0, int(floor(log2(max(pdfTextureSize.x, pdfTextureSize.y)))) - 1);", "int lastMipLevel = 0;"},
        {.name = "the importance turned half round for picks and chances alike", .arm = SKY_ALONE, .pass = NO_PASS, .plant = [](Arm* arm) { arm->map = turned; }},
        {"the game's cube in a black map's place", BLACK_MAP, 3, L"rt_sky.hlsli", "if (env_fit[0].form != 0u) return EnvEval(direction, mip);", "if (false) return EnvEval(direction, mip);"},
        {"a NaN written where no sky comes", BLACK_MAP, 3, L"rt_di_shade.hlsl", "di_sky[pixel] = float4(DiRounded(DiKept(arriving), false), 0.f);",
         "di_sky[pixel] = float4(any(arriving > 0.f) ? arriving : (float3)asfloat(0x7FC00000u), 0.f);"},
        {"the history weighed by the real colour, the other passes by the least", DARK_GROUND, 1, BRIDGE, LEAST, "? 0u : 0u;", " mean,"},
        {"the least colour in the shading too", DARK_GROUND, EVERY_PASS, L"rt_di_surface.hlsli", LIT_SURFACE, LIT_SURFACE_RAISED, " the rest,"},
        {"the smoke before the sky left out", SMOKE_OVER, 3, L"rt_di_shade.hlsl", "if (any(arriving > 0.f) && (di_flags & DI_SMOKE) != 0u) {", "if (false) {"},
        {"its ray the other way", SMOKE_OVER, 3, L"rt_di_shade.hlsl", SMOKE_BEFORE_SKY, "arriving *= SmokeAlong(start, -direction, "},
        {"the smoke along the surface's normal", SMOKE_BESIDE, 3, L"rt_di_shade.hlsl", SMOKE_BEFORE_SKY, "arriving *= SmokeAlong(start, surface.normal, "},
        {"the sky without what the shine leaves", SHARES, 3, L"rt_di_shade.hlsl", SKY_SHARE, "", " mean,"},
        {"the sky's share twice", SHARES, 3, L"rt_di_shade.hlsl", SKY_SHARE, "const float3 left_once = DiMatteLeft(pixel, surface, direction, false); arriving *= left_once * left_once;", " mean,"},
        {"the sky's share on the other side", SHARES, 3, L"rt_di_shade.hlsl", SKY_SHARE, "arriving *= DiMatteLeft(pixel, surface, reflect(direction, surface.normal), false);", " mean,"},
        {"skin's two rules changed for each other", SHARES, 3, L"rt_di_shade.hlsl", "if (skin && wrapped) {", "if (skin && !wrapped) {", " the rest, skin"},
        {"a real torch without what the shine leaves", SHARES, 3, L"rt_di_shade.hlsl", TORCH_SHARE, "", " the rest,"},
        {"a real torch's share on its shine too", SHARES, 3, L"rt_di_shade.hlsl", TORCH_SHARE,
         "{ const float3 left_there = DiMatteLeft(id.xy, surface, normalize(light_sample.position - surface.position), true); matte *= left_there; shine *= left_there; }", " the rest,"},
        {"the share on the lamp of the game's look", SHARES, 3, L"rt_di_shade.hlsl", GAME_LAMP,
         "light = DiLight(surface.texel, surface.position, torch, light_sample.position) * DiMatteLeft(id.xy, surface, normalize(light_sample.position - surface.position), true) * reaching;", " the rest,"},
        {"the mark left out", SHARES, 3, L"rt_di_shade.hlsl", SKY_MARK, "0.f);", " marks;"},
        {"the mark without a memory", SHARES, 3, L"rt_di_shade.hlsl", SKY_MARK, "1.f);", " marks;"},
    }};
    for (const Fault& fault : FAULTS) {
      Kernels shaders = ours;
      Arm arm = arms[fault.arm];
      if (one_part != 0 && part_of(arm) != one_part) continue;
      if (fault.pass == NO_PASS) {
        fault.plant(&arm);
      } else if (fault.pass == EVERY_PASS) {
        for (Shader& shader : shaders) shader = with_mutant(shader, fault.file, fault.from, fault.to);
      } else {
        shaders[fault.pass] = with_mutant(ours[fault.pass], fault.file, fault.from, fault.to);
      }
      Found now;
      CHECK(measure(arm, shaders, &now));
      std::string by;
      if (fault.arm == SKY_ALONE && !calm(now)) by += " no calmer than the ray alone;";
      if (now.marks != 0) by += std::format(" {} marks;", now.marks);
      for (size_t kind = 0; kind < CLASSES; ++kind) {
        if (arm.level && kind >= SKIN) continue;
        if (!(std::abs(now.mean[kind] - 1.0) <= BAR + (3.0 * now.error[kind]))) by += std::format(" mean, {};", CLASS_NAMES[kind]);
        if (now.noise[kind] > 1.2 * right[fault.arm].noise[kind]) by += std::format(" noise, {};", CLASS_NAMES[kind]);
        if (rest_told(arm, kind) && !(std::abs(now.rest[kind] - 1.0) <= BAR + (3.0 * now.rest_error[kind]))) by += std::format(" the rest, {};", CLASS_NAMES[kind]);
      }
      const bool caught = by.find(fault.by) != std::string::npos;
      part41 = part41 && caught;
      std::printf("%s %d mutant (%s; %s), caught by:%s%s\n", caught ? "PASS" : "FAIL", part_of(arm), fault.name, arm.name, by.empty() ? " nothing" : by.c_str(), say(now).c_str());
    }
    // The same passes of the repository before the sky, 8 frames without it.
    std::array<char, MAX_PATH> before = {};
    if (GetEnvironmentVariableA("TW_RT_DI_BEFORE", before.data(), static_cast<DWORD>(before.size())) != 0) {
      // Solids and torches over them: the last fault above leaves its cloth, whose light the repository before gave to the front alone.
      fill(positions_texture.Get(), placed.data(), 16);
      fill(last_positions_texture.Get(), placed.data(), 16);
      fill(sun_texture.Get(), day.data(), 16);
      fill(surface_texture.Get(), kinds_of_surface.data(), 16);
      fill(previous_surface_texture.Get(), kinds_of_surface.data(), 16);
      for (uint32_t light = 0; light < 29; ++light) lights[light][1] = 1.6f;
      std::array<std::vector<std::vector<uint8_t>>, 2> planes;
      for (size_t old = 0; old < planes.size(); ++old) {
        std::array<Shader, 4> shaders = shipped;
        for (Shader& shader : shaders) shader.repository = (old == 1) ? std::string(before.data()) : std::string();
        scene_tlas = shaded;
        for (auto& tile_list : tile_lists) {
          tile_list.resize(29);
          std::iota(tile_list.begin(), tile_list.end(), 0u);
        }
        std::array<Pass, 4> steps;
        for (size_t step = 0; step < steps.size(); ++step) CHECK(make_pass(shaders[step], &steps[step]));
        light_total = 29;
        for (uint32_t light = 0; light < 29; ++light) reinterpret_cast<uint8_t*>(previous.data())[light] = static_cast<uint8_t>(light);
        keep_lights();
        const std::array<Float4, 4> no_sun = {};
        const ComPtr<ID3D12Resource> last_sun = default_buffer(no_sun.data(), sizeof(no_sun));
        std::map<std::string, Bound> bound = di_bound();
        bound["sun_share"] = {share.Get(), DXGI_FORMAT_R16G16_FLOAT};
        bound["visibility"] = {seen_texture.Get(), DXGI_FORMAT_R8_UNORM};
        bound["di_sun_origin[0]"] = {starts[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
        bound["di_sun_origin[1]"] = {starts[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
        bound["di_last_sun"] = {last_sun.Get(), DXGI_FORMAT_UNKNOWN, 4, sizeof(Float4)};
        for (uint32_t frame = 1; frame <= 8; ++frame) {
          CHECK(prepare(steps, false, frame, DI_SUN | ((frame == 1) ? 0u : DI_HISTORY)));
          const RTXDI_Parameters settings = MakeDiParameters(WithoutSky(FULLSAMPLE_UNBIASED), HISTORY_R, 0,
                                                             {.reservoirs = layout, .arrays = arrays(), .permutation_random = frame * 2654435761u});
          for (Pass& step : steps) {
            bind_pass(&step, bound);
            set_bytes(&step, "Lights", "di_settings", &settings, sizeof(settings));
            set_bytes(&step, "Settings", "sun_cone", &SUN_CONE, sizeof(SUN_CONE));
            set_uint(&step, "Paths", "path_flags", (frame % 2 == 0) ? PARITY : 0u);
            CHECK(dispatch(&step));
          }
          last_array = arrays().shadingInputBufferIndex;
        }
        planes[old].push_back(read_texture(light_textures[0].Get(), 8));
        planes[old].push_back(read_texture(light_textures[1].Get(), 8));
        planes[old].push_back(read_texture(share.Get(), 4));
        planes[old].push_back(read_buffer(reservoirs.Get(), last_array * array_bytes, array_bytes));
        last_array = 0;
      }
      const bool lit = std::ranges::any_of(planes[0][0], [](uint8_t byte) { return byte != 0; });
      const bool same = lit && planes[0] == planes[1];
      part41 = part41 && same;
      std::array<size_t, 4> other = {};  // bytes
      for (size_t plane = 0; plane < other.size(); ++plane) {
        for (size_t byte = 0; byte < planes[0][plane].size(); ++byte) other[plane] += (planes[0][plane][byte] != planes[1][plane][byte]) ? 1 : 0;
      }
      std::printf("%s 41 without the sky, 8 frames: the light, the sun's share and the reservoirs bit for bit those of the repository before (%d; other bytes: %zu, %zu, %zu, %zu)\n", same ? "PASS" : "FAIL", same ? 1 : 0, other[0],
                  other[1], other[2], other[3]);
    } else {
      std::printf("NOT RUN 41 without the sky against the repository before (run.ps1 -Before)\n");
    }
    failures += part41 ? 0 : 1;
    scene_tlas = open_floor;

    // 42. rt_lights over a flat picture, every second tile across cloth; first one torch that all reach, then 40, the first four under the picture.
    {
      constexpr uint32_t TORCH_SHEETS = 4096;  // rt_lights.hlsli PATH_TORCH_SHEETS
      constexpr uint32_t MANY = 40;
      constexpr uint32_t UNDER = 4;
      std::vector<Float4> marks(size_t{WIDTH} * HEIGHT, {0.f, 1.f, 0.f, 2.f});
      for (size_t pixel = 0; pixel < marks.size(); ++pixel) marks[pixel][3] += ((((pixel % WIDTH) / TILE) & 1) != 0) ? 64.f : 0.f;  // material_id.hlsli GUIDE_SHEET
      const ComPtr<ID3D12Resource> guides = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      fill(guides.Get(), marks.data(), 16);
      fill(positions_texture.Get(), positions.data(), 16);
      CHECK(execute());
      staging.clear();
      struct Wrong {
        std::array<uint32_t, 2> pixels = {};  // solids, cloth: not whose they must be
        std::array<uint32_t, 2> lists = {};   // tiles
      };
      const auto judge = [&](const Shader& shader, uint32_t path_flags, Wrong* wrong) {
        Pass pass;
        if (!make_pass(shader, &pass)) return false;
        std::map<std::string, Bound> bound = di_bound();
        bound["guide_normals"] = {guides.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT};
        bind_pass(&pass, bound);
        bool ran = true;
        for (const uint32_t torches : {1u, MANY}) {
          for (uint32_t light = 0; light < torches; ++light) lights[light] = {1.6f + (0.01f * static_cast<float>(light)), (torches > 1 && light < UNDER) ? -2.f : 2.f, 0.9f, 60.f};
          fill(mask_texture.Get(), zero_history.data(), 4);
          fill(history_textures[1].Get(), std::vector<uint32_t>(zero_history.size(), 7u).data(), 4);
          light_total = torches;
          set_constants(&pass, 1, 0, RECONSTRUCTED);
          set_uint(&pass, "Paths", "path_flags", path_flags);  // no PARITY: this trace writes the second history
          ran = ran && execute() && dispatch(&pass);
          light_total = LIGHTS;
          staging.clear();
          if (!ran) return false;
          std::array<std::vector<uint32_t>, 2> words;
          for (size_t which = 0; which < words.size(); ++which) {
            const std::vector<uint8_t> bytes = read_texture(((which == 0) ? mask_texture : history_textures[1]).Get(), 4);
            words[which].resize(bytes.size() / 4);
            std::memcpy(words[which].data(), bytes.data(), bytes.size());
          }
          for (uint32_t tile = 0; tile < TILES_X * TILES_Y; ++tile) {
            const size_t cloth = tile % TILES_X & 1u;
            const bool as_cloth = cloth != 0 && (path_flags & TORCH_SHEETS) != 0;
            if (torches == 1) {
              for (uint32_t pixel = 0; pixel < TILE * TILE; ++pixel) {
                const size_t at = (((size_t{tile} / TILES_X) * TILE + (pixel / TILE)) * WIDTH) + ((tile % TILES_X) * TILE) + (pixel % TILE);
                // The memory's: its mask word and its history's 0. The game's: the torch, lit, in both.
                const bool memory = words[0][at] == 0u && words[1][at] == 0u;
                const bool game = (words[0][at] & 1u) != 0u && (words[1][at] & 1u) != 0u;
                wrong->pixels[cloth] += (as_cloth ? memory : game) ? 0 : 1;
              }
            } else {
              bool right = true;
              for (uint32_t slot = 0; slot < 32; ++slot) {
                const uint32_t word = words[0][(size_t{HEIGHT + ((tile / TILES_X) * 2) + (slot >> 4)} * WIDTH) + ((tile % TILES_X) * 4) + ((slot >> 2) & 3)];
                right = right && ((word >> ((slot & 3) * 8)) & 0xFFu) == (as_cloth ? slot : slot + UNDER);
              }
              wrong->lists[cloth] += right ? 0 : 1;
            }
          }
        }
        return true;
      };
      const Shader memory_bits = {.file = L"rt_lights.cs_6_5.hlsl", .defines = {L"LIGHTS_DI"}};
      Wrong now, without_flag, left_to_game, listed_last_there;
      CHECK(judge(memory_bits, TORCH_SHEETS, &now));
      CHECK(judge(memory_bits, 0, &without_flag));
      CHECK(judge(with_mutant(memory_bits, L"rt_lights_pixel.hlsli", "PATH_LIGHT_MEMORY) != 0u || sheet ||", "PATH_LIGHT_MEMORY) != 0u ||"), TORCH_SHEETS, &left_to_game));
      CHECK(judge(with_mutant(memory_bits, L"rt_lights_pixel.hlsli", "if (!planar || sheet ||", "if (!planar ||"), TORCH_SHEETS, &listed_last_there));
      const auto none = [](const Wrong& wrong) { return wrong.pixels == std::array<uint32_t, 2>{} && wrong.lists == std::array<uint32_t, 2>{}; };
      constexpr uint32_t CLOTH_TILES = TILES_X / 2 * TILES_Y;
      const bool part42 = none(now) && none(without_flag) && left_to_game.pixels[0] == 0 && left_to_game.pixels[1] == CLOTH_TILES * TILE * TILE
                          && listed_last_there.lists[0] == 0 && listed_last_there.lists[1] == CLOTH_TILES;
      const auto told = [](const Wrong& wrong) { return std::format("pixels {} solid, {} cloth, lists {} and {}", wrong.pixels[0], wrong.pixels[1], wrong.lists[0], wrong.lists[1]); };
      std::printf("%s 42 the torches' bits on cloth, wrong: %s; without the flag: %s (0 each)\n   mutant (cloth with one torch left to the game): %s (every cloth pixel)\n"
                  "   mutant (the torches behind cloth listed last): %s (every cloth tile)\n",
                  part42 ? "PASS" : "FAIL", told(now).c_str(), told(without_flag).c_str(), told(left_to_game).c_str(), told(listed_last_there).c_str());
      failures += part42 ? 0 : 1;
      fill(history_textures[1].Get(), zero_history.data(), 4);
    }
    kinds = kept_kinds_of_lights;

    // 44. The sun on cloth.
    if (one_part == 0) {
      constexpr uint32_t CLOTH_RAYS = 16u | 33554432u;  // rt_scene.hlsli CLOTH_LIGHT, rt_sun.hlsli SHEETS_MET
      constexpr uint32_t TINT = 1048576u;               // rt_camera.hlsli PATH_TINT
      constexpr uint8_t SHARE = 89;                     // THIN_TRANSMITTANCE in 8 bits
      const std::array<std::array<float, 3>, 3> elsewhere = {{{200.f, 0.f, 200.f}, {201.f, 0.f, 200.f}, {200.f, 0.f, 201.f}}};
      std::vector<std::array<float, 3>> sheet;
      add_flat(&sheet, -50.f, -50.f, 50.f, 50.f, 0.f);
      Scene sheet_scene;
      CHECK(make_scene(elsewhere, &sheet_scene, sheet));
      const std::array<std::array<uint32_t, 4>, 2> kept_records = {{{}, {0, 0, 2u << 16, 0}}};  // the solid, RECORD_THIN
      const ComPtr<ID3D12Resource> kinds_of_things = default_buffer(kept_records.data(), sizeof(kept_records));
      const ComPtr<ID3D12Resource> filter = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
      const std::array<Float4, 4> no_sun = {};
      const ComPtr<ID3D12Resource> last_sun = default_buffer(no_sun.data(), sizeof(no_sun));
      std::map<std::string, Bound> bound = di_bound();
      bound["sun_share"] = {share.Get(), DXGI_FORMAT_R16G16_FLOAT};
      bound["sun_share_tint"] = {filter.Get(), DXGI_FORMAT_R8G8B8A8_UNORM};
      bound["records"] = {kinds_of_things.Get(), DXGI_FORMAT_R32G32B32A32_UINT, 2};
      bound["visibility"] = {seen_texture.Get(), DXGI_FORMAT_R8_UNORM};
      bound["di_sun_origin[0]"] = {starts[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_sun_origin[1]"] = {starts[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_last_sun"] = {last_sun.Get(), DXGI_FORMAT_UNKNOWN, 4, sizeof(Float4)};
      for (auto& tile_list : tile_lists) tile_list.clear();
      std::vector<uint32_t> mask;
      std::vector<std::array<uint32_t, 4>> members;
      mask_and_members(false, &mask, &members);
      fill(mask_texture.Get(), mask.data(), 4);
      fill(members_texture.Get(), members.data(), 16);
      fill(positions_texture.Get(), placed.data(), 16);
      fill(last_positions_texture.Get(), placed.data(), 16);
      fill(surface_texture.Get(), cloth_surface.data(), 16);
      fill(previous_surface_texture.Get(), cloth_surface.data(), 16);
      CHECK(execute());
      scene_tlas = sheet_scene.tlas.Get();
      // 64 x 64 pixels of the cloth, of skin and of the cloth without a light model: K's mean, the filter's alpha (-1: not one everywhere), the pixels with
      // a colour in it.
      constexpr std::array<uint32_t, 3> FIRST_ROWS = {1300, SKIN_ROWS + 8, PLAIN_ROWS + 8};
      struct Shown {
        std::array<double, 3> shares = {};
        std::array<int, 3> alphas = {};
        uint32_t coloured = 0;
      };
      std::vector<Float4> low = night;  // 9 degrees under the cloth's plane
      const float low_length = std::hypot(0.9f, 0.15f, 0.4f);
      low[0] = {0.9f / low_length, -0.15f / low_length, 0.4f / low_length, 1.f};
      const auto draw = [&](const std::array<Shader, 4>& shaders, const std::vector<Float4>& sun_there, uint32_t di_flags, Shown* shown) {
        fill(sun_texture.Get(), sun_there.data(), 16);
        if (!execute()) return false;
        std::array<Pass, 4> steps;
        for (size_t step = 0; step < steps.size(); ++step) {
          if (!make_pass(shaders[step], &steps[step])) return false;
          bind_pass(&steps[step], bound);
        }
        light_total = 0;
        const RTXDI_Parameters settings = MakeDiParameters(WithoutSky(FULLSAMPLE_ULTRA), HISTORY_R, 0, {.reservoirs = layout, .arrays = arrays(), .permutation_random = 1u});
        bool ran = true;
        for (Pass& step : steps) {
          set_constants(&step, 1, DI_SUN | di_flags, RECONSTRUCTED | CLOTH_RAYS);
          set_bytes(&step, "Lights", "di_settings", &settings, sizeof(settings));
          set_bytes(&step, "Settings", "sun_cone", &SUN_CONE, sizeof(SUN_CONE));
          set_uint(&step, "Paths", "path_flags", TINT);
          set_bytes(&step, "Paths", "view_projection", LOOKING_DOWN.data(), sizeof(LOOKING_DOWN));
          set_bytes(&step, "Paths", "previous_view_projection", LOOKING_DOWN.data(), sizeof(LOOKING_DOWN));
          ran = ran && dispatch(&step);
        }
        light_total = LIGHTS;
        if (!ran) return false;
        const std::vector<uint8_t> shares = read_texture(share.Get(), 4);
        const std::vector<uint8_t> filters = read_texture(filter.Get(), 4);
        for (size_t place_of = 0; place_of < FIRST_ROWS.size(); ++place_of) {
          for (uint32_t y = FIRST_ROWS[place_of]; y < FIRST_ROWS[place_of] + 64; ++y) {
            for (uint32_t x = 1350; x < 1350 + 64; ++x) {
              const size_t pixel = (size_t{y} * WIDTH) + x;
              const int alpha = filters[(pixel * 4) + 3];
              if (x == 1350 && y == FIRST_ROWS[place_of]) shown->alphas[place_of] = alpha;
              if (alpha != shown->alphas[place_of]) shown->alphas[place_of] = -1;
              shown->shares[place_of] += half(shares, pixel * 2) / 4096.0;
              if (place_of != 1 && (filters[pixel * 4] | filters[(pixel * 4) + 1] | filters[(pixel * 4) + 2]) != 0) ++shown->coloured;
            }
          }
        }
        return true;
      };
      const auto split = [](const Shown& shown) {
        return std::abs(shown.shares[0] - 1.0) <= 0.01 && std::abs(shown.shares[2] - 1.0) <= 0.01 && shown.alphas == std::array<int, 3>{SHARE, 0, SHARE} && shown.coloured == 0;
      };
      const auto told = [](const Shown& shown) {
        return std::format("K {:.4f}, without a model {:.4f}, alpha {}, skin {}, without a model {}, {} pixels coloured", shown.shares[0], shown.shares[2], shown.alphas[0], shown.alphas[1],
                           shown.alphas[2], shown.coloured);
      };
      std::array<Shown, 2> with_flag;  // the sun above, below
      std::array<Shown, 2> without;
      for (size_t below = 0; below < 2; ++below) {
        CHECK(draw(shipped, (below == 1) ? night : day, DI_SUN_SHEETS, &with_flag[below]));
        CHECK(draw(shipped, (below == 1) ? night : day, 0, &without[below]));
      }
      Shown low_sun;
      CHECK(draw(shipped, low, DI_SUN_SHEETS, &low_sun));
      const auto front_alone = [](const Shown& shown, double lit) { return std::abs(shown.shares[0] - lit) <= 0.01 && shown.alphas == std::array<int, 3>{} && shown.coloured == 0; };
      bool part44 = split(with_flag[0]) && split(with_flag[1]) && split(low_sun) && front_alone(without[0], 1.0) && front_alone(without[1], 0.0);
      std::printf("%s 44 the sun on cloth: above %s; under it %s; low under it %s (K 1, alpha 89, skin 0, no colour)\n   without the flag: above %s; under it %s (K 1 and 0, alpha 0)\n", part44 ? "PASS" : "FAIL",
                  told(with_flag[0]).c_str(), told(with_flag[1]).c_str(), told(low_sun).c_str(), told(without[0]).c_str(), told(without[1]).c_str());
      struct Fault {
        const char* name;
        const wchar_t* file;
        const char* from;
        const char* to;
      };
      constexpr std::array<Fault, 3> FAULTS = {{
          {"the memory asks the front alone", BRIDGE, "((di_flags & DI_SUN_SHEETS) != 0u) ? surface.transmittance : 0.f", "0.f"},
          {"the sun's rays start in front of cloth", L"rt_camera.hlsli", "((dot(normal, toward) >= 0.f) ? normal : -normal) * QuarterPixel(position.xyz)", "normal * QuarterPixel(position.xyz)"},
          {"the share left out of the filter's alpha", L"rt_di_shade.hlsl", "? LightSurfaceThrough(light_surface[pixel]) : 0.f", "? 0.f : 0.f"},
      }};
      for (const Fault& fault : FAULTS) {
        std::array<Shader, 4> shaders = shipped;
        for (Shader& shader : shaders) {
          // (Each planted text must be in the pass's files: the last pass alone has its own.)
          if (std::wstring_view(fault.file) != L"rt_di_shade.hlsl" || &shader == &shaders[3]) shader = with_mutant(shader, fault.file, fault.from, fault.to);
        }
        Shown shown;
        CHECK(draw(shaders, low, DI_SUN_SHEETS, &shown));
        part44 = part44 && !split(shown);
        std::printf("%s 44 mutant (%s; the sun low under it): %s\n", split(shown) ? "FAIL" : "PASS", fault.name, told(shown).c_str());
      }
      failures += part44 ? 0 : 1;
      scene_tlas = open_floor;
    }
    lights = {};
    colours = {};
    for (uint32_t light = 0; light < LIGHTS; ++light) {
      lights[light] = {1.6f, 2.f, 0.9f, 20.f};
      colours[light] = {1.f, 1.f, 1.f, 1.f};
    }
    light_size = 0.1f;
    previous.fill(0xFFFFFFFFu);
    light_total = LIGHTS;
    listed_last = 0;
    tile_lists = kept_lists;
    const std::vector<std::array<uint16_t, 4>> no_starts(size_t{WIDTH} * HEIGHT);
    for (const ComPtr<ID3D12Resource>& origins : origin_textures) fill(origins.Get(), no_starts.data(), 8);
    fill(positions_texture.Get(), positions.data(), 16);
    fill(last_positions_texture.Get(), last_positions.data(), 16);
    fill(surface_texture.Get(), surface.data(), 16);
    fill(previous_surface_texture.Get(), surface.data(), 16);
    fill(sun_texture.Get(), sun.data(), 16);
    CHECK(execute());
    if (only == "41" || one_part != 0) {
      const std::string parts = (one_part != 0) ? std::format("0, 42 and {}", one_part) : "0, 41, 42, 44, 46 and 47";
      std::printf("%s (parts %s alone)\n", failures == 0 ? "ALL PASSED" : "FAILED", parts.c_str());
      return failures == 0 ? 0 : 1;
    }
  }

  // Parts 1-3 with the members as rt_lights writes them; part 2's CONTROL with them off.
  std::vector<std::vector<uint32_t>> picks(TILES_X * TILES_Y, std::vector<uint32_t>(LIGHTS, 0u));
  uint32_t unlisted_initial = 0;
  uint32_t invalid_initial = 0;
  uint32_t weight_off = 0;
  uint32_t unlisted_spatial = 0;
  uint32_t unlisted_spatial_off = 0;
  uint32_t shade_bad = 0;
  double max_weight_error = 0.0;
  for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
    for (const bool members_off : {false, true}) {
      std::vector<RTXDI_PackedDIReservoir> initial;
      std::vector<RTXDI_PackedDIReservoir> shaded;
      std::vector<uint8_t> slm;
      std::vector<uint8_t> skin;
      CHECK(run(members_off, frame, DI_NO_TEMPORAL, &initial, &shaded, &slm, &skin));
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const RTXDI_PackedDIReservoir& first = initial[place(x, y)];
          const RTXDI_PackedDIReservoir& last = shaded[place(x, y)];
          const uint32_t first_light = first.lightData & 0x7FFFFFFFu;
          const uint32_t last_light = last.lightData & 0x7FFFFFFFu;
          if (!members_off) {
            if ((first.lightData & 0x80000000u) == 0) {
              ++invalid_initial;
            } else {
              if (!listed(x, y, first_light)) ++unlisted_initial;
              if (first_light < LIGHTS) ++picks[(y / TILE) * TILES_X + (x / TILE)][first_light];
              const double expected = static_cast<double>(tile_lists[(y / TILE) * TILES_X + (x / TILE)].size());
              const double error = std::abs(first.weight - expected) / expected;
              max_weight_error = std::max(max_weight_error, error);
              if (error > 1e-4) ++weight_off;
            }
            if ((last.lightData & 0x80000000u) != 0 && !listed(x, y, last_light)) ++unlisted_spatial;
            const double light = half(slm, (size_t{y} * WIDTH + x) * 4);
            const double skin_light = half(skin, (size_t{y} * WIDTH + x) * 4);
            if (!(std::isfinite(light) && light > 0.0) || skin_light != 0.0) ++shade_bad;
          } else if ((last.lightData & 0x80000000u) != 0 && !listed(x, y, last_light)) {
            ++unlisted_spatial_off;
          }
        }
      }
    }
  }
  // Chi-square of the picks against uniform over each tile's list.
  double chi_square = 0.0;
  double freedom = 0.0;
  for (uint32_t tile = 0; tile < TILES_X * TILES_Y; ++tile) {
    const auto& tile_list = tile_lists[tile];
    uint32_t total = 0;
    for (const uint32_t light : tile_list) total += picks[tile][light];
    const double expected = static_cast<double>(total) / static_cast<double>(tile_list.size());
    for (const uint32_t light : tile_list) chi_square += (picks[tile][light] - expected) * (picks[tile][light] - expected) / expected;
    freedom += static_cast<double>(tile_list.size() - 1);
  }
  const double z = (freedom > 0.0) ? (chi_square - freedom) / std::sqrt(2.0 * freedom) : 0.0;
  const bool part1 = unlisted_initial == 0 && invalid_initial == 0 && weight_off == 0 && std::abs(z) <= 4.0;
  std::printf("%s 1 initial sampling: %u unlisted picks, %u invalid reservoirs, %u weights off n (largest %.2e), chi-square %.1f over %.0f (z %.2f)\n",
              part1 ? "PASS" : "FAIL", unlisted_initial, invalid_initial, weight_off, max_weight_error, chi_square, freedom, z);
  const bool part2 = unlisted_spatial == 0 && unlisted_spatial_off > 0;
  std::printf("%s 2 spatial reuse: %u unlisted lights in the output; CONTROL members off: %u (must be > 0)\n", part2 ? "PASS" : "FAIL", unlisted_spatial,
              unlisted_spatial_off);
  const bool part3 = shade_bad == 0;
  std::printf("%s 3 shading: %u pixels with the slm light not finite and > 0 or the skinlm light not 0\n", part3 ? "PASS" : "FAIL", shade_bad);
  failures += part1 ? 0 : 1;
  failures += part2 ? 0 : 1;
  failures += part3 ? 0 : 1;

  // 4. The last trace's lights the same (light_previous: each its own place), its reservoirs empty with M 20; this frame
  // without temporal reuse is the reference.
  for (uint32_t light = 0; light < LIGHTS; ++light) {
    previous[light >> 2] = (previous[light >> 2] & ~(0xFFu << ((light & 3) * 8))) | (light << ((light & 3) * 8));
  }
  keep_lights();
  std::vector<RTXDI_PackedDIReservoir> empty_history(size_t{layout.reservoirArrayPitch} * ARRAYS, RTXDI_PackedDIReservoir{});
  for (RTXDI_PackedDIReservoir& reservoir : empty_history) reservoir.mVisibility = 20u << 18;
  const auto mean_slm = [&](uint32_t di_flags, double* mean) {
    if (!load_history(empty_history)) return false;
    std::vector<RTXDI_PackedDIReservoir> initial;
    std::vector<RTXDI_PackedDIReservoir> shaded;
    std::vector<uint8_t> slm;
    std::vector<uint8_t> skin;
    if (!run(false, FRAMES + 1, di_flags, &initial, &shaded, &slm, &skin)) return false;
    double sum = 0.0;
    for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) sum += half(slm, pixel * 4);
    *mean = sum / (double{WIDTH} * HEIGHT);
    return true;
  };
  double reference = 0.0;
  double ray_traced = 0.0;
  double basic = 0.0;
  double off = 0.0;
  CHECK(mean_slm(DI_NO_TEMPORAL | DI_NO_SPATIAL, &reference));
  CHECK(mean_slm(DI_HISTORY | DI_NO_SPATIAL | (0u << DI_BIAS_SHIFT), &ray_traced));
  CHECK(mean_slm(DI_HISTORY | DI_NO_SPATIAL | (1u << DI_BIAS_SHIFT), &basic));
  CHECK(mean_slm(DI_HISTORY | DI_NO_SPATIAL | (3u << DI_BIAS_SHIFT), &off));
  // The first frame without a history: the spatial reuse alone, every reservoir's M 1.
  double spatial_alone = 0.0;
  double naive_discounted = 0.0;
  CHECK(mean_slm(DI_NO_TEMPORAL, &spatial_alone));
  {
    Pass discounting;
    Shader discount = shipped[2];
    discount.defines.emplace_back(L"CONTROL_DI_DISCOUNT_NAIVE");
    CHECK(make_pass(discount, &discounting));
    std::swap(passes[2], discounting);
    CHECK(mean_slm(DI_NO_TEMPORAL, &naive_discounted));
    std::swap(passes[2], discounting);
  }
  empty_history = std::vector<RTXDI_PackedDIReservoir>();  // its last use: 800 MB at 4K
  const auto ratio = [&](double value) { return (reference > 0.0) ? value / reference : 0.0; };
  constexpr double EMPTY_SHARE = 1.0 / (HISTORY_FRAMES + 1.0);  // this frame's sample among the empty history's
  const bool part4 = reference > 0.0 && std::abs(ratio(ray_traced) - 1.0) <= 0.01 && std::abs(ratio(basic) - 1.0) <= 0.01 && std::abs(ratio(off) - EMPTY_SHARE) <= 0.01;
  std::printf("%s 4 temporal bias correction: the light over the one-frame reference: ray traced %.4f, basic %.4f (each within 1 %%); CONTROL off %.4f "
              "(%.4f within 0.01)\n",
              part4 ? "PASS" : "FAIL", ratio(ray_traced), ratio(basic), ratio(off), EMPTY_SHARE);
  const bool part4_spatial = std::abs(ratio(spatial_alone) - 1.0) <= 0.01 && ratio(naive_discounted) < 0.5;
  std::printf("%s 4 the first frame without a history: the spatial reuse's light %.4f of the reference (within 1 %%); CONTROL naive samples discounted %.4f "
              "(must be < 0.5)\n",
              part4_spatial ? "PASS" : "FAIL", ratio(spatial_alone), ratio(naive_discounted));
  failures += part4 ? 0 : 1;
  failures += part4_spatial ? 0 : 1;

  // 5. Every light's colour (2, -0.5, 1): its luminance > 0 (picked), its green negative.
  for (uint32_t light = 0; light < LIGHTS; ++light) colours[light] = {2.f, -0.5f, 1.f, 1.f};
  uint32_t tinted_bad = 0;
  {
    std::vector<RTXDI_PackedDIReservoir> initial;
    std::vector<RTXDI_PackedDIReservoir> shaded;
    std::vector<uint8_t> slm;
    std::vector<uint8_t> skin;
    CHECK(run(false, FRAMES + 2, DI_NO_TEMPORAL, &initial, &shaded, &slm, &skin));
    for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
      const double red = half(slm, pixel * 4);
      const double green = half(slm, pixel * 4 + 1);
      if (!(std::isfinite(red) && red > 0.0) || green != 0.0) ++tinted_bad;
    }
  }
  const bool part5 = tinted_bad == 0;
  std::printf("%s 5 negative colour channel: %u pixels with the slm light not finite and > 0 or its green not 0\n", part5 ? "PASS" : "FAIL", tinted_bad);
  failures += part5 ? 0 : 1;

  // 6. Light translation: this trace's light k was the last trace's (k + 5) % LIGHTS, light 1 new (255), so the last
  // trace's light 6 is gone; every tile lists lights 0-32 but 5. The history (M 20, W 1000, uv (0, 1): its picks marked)
  // holds the last trace's light 5 (this trace's 0) at x < WIDTH / 2, the gone light 6 at the others.
  for (auto& tile_list : tile_lists) {
    tile_list.clear();
    for (uint32_t light = 0; light <= 32; ++light) {
      if (light != 5) tile_list.push_back(light);
    }
  }
  for (auto& colour : colours) colour = {1.f, 1.f, 1.f, 1.f};
  constexpr uint32_t HISTORY_UV = 0xFFFF0000u;
  std::vector<RTXDI_PackedDIReservoir> translated(size_t{layout.reservoirArrayPitch} * ARRAYS, RTXDI_PackedDIReservoir{});
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) {
      for (uint32_t array = 0; array < ARRAYS; ++array) {
        translated[(size_t{array} * layout.reservoirArrayPitch) + place(x, y)] = {.lightData = LIGHT_VALID | ((x < WIDTH / 2) ? 5u : 6u),
                                                                                  .uvData = HISTORY_UV,
                                                                                  .mVisibility = 20u << 18,
                                                                                  .targetPdf = 1.f,
                                                                                  .weight = 1000.f};
      }
    }
  }
  // The history's picks after the temporal pass (spatial off), by their light: 0 (the last trace's 5 carried), 6 (the gone
  // light's history kept) or another. By light, not by half: the permutation takes a pixel's history from up to 3 pixels
  // away (RTXDI_ApplyPermutationSampling), across the halves' border too.
  const auto history_picks = [&](bool permuted, uint32_t* carried, uint32_t* wrong, uint32_t* gone) {
    for (uint32_t light = 0; light < LIGHTS; ++light) {
      const uint32_t last_place = (!permuted) ? light : ((light == 1) ? 255u : ((light + 5) % LIGHTS));
      previous[light >> 2] = (previous[light >> 2] & ~(0xFFu << ((light & 3) * 8))) | (last_place << ((light & 3) * 8));
    }
    if (!load_history(translated)) return false;
    std::vector<RTXDI_PackedDIReservoir> initial;
    std::vector<RTXDI_PackedDIReservoir> shaded;
    std::vector<uint8_t> slm;
    std::vector<uint8_t> skin;
    if (!run(false, FRAMES + 3, DI_HISTORY | DI_NO_SPATIAL, &initial, &shaded, &slm, &skin)) return false;
    *carried = 0;
    *wrong = 0;
    *gone = 0;
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const RTXDI_PackedDIReservoir& output = shaded[place(x, y)];
        if (output.uvData != HISTORY_UV || (output.lightData & LIGHT_VALID) == 0) continue;
        const uint32_t light = output.lightData & ~LIGHT_VALID;
        if (light == 0) {
          ++*carried;
        } else if (light == 6) {
          ++*gone;
        } else {
          ++*wrong;
        }
      }
    }
    return true;
  };
  uint32_t carried = 0;
  uint32_t wrong = 0;
  uint32_t gone = 0;
  uint32_t carried_identity = 0;
  uint32_t wrong_identity = 0;
  uint32_t gone_identity = 0;
  CHECK(history_picks(true, &carried, &wrong, &gone));
  CHECK(history_picks(false, &carried_identity, &wrong_identity, &gone_identity));
  translated = std::vector<RTXDI_PackedDIReservoir>();  // its last use: 800 MB at 4K
  constexpr uint32_t GROUP = WIDTH / 2 * HEIGHT;
  const bool part6 = carried >= GROUP * 9 / 10 && wrong == 0 && gone == 0 && carried_identity == 0 && gone_identity > 0;
  std::printf("%s 6 light translation: the last trace's light 5 carried as light 0 at %u pixels (>= 90 %% of its %u), %u history picks as "
              "another light, the gone light's history picked at %u (must be 0); CONTROL light_previous each its own place: carried %u (must be "
              "0), the gone light picked %u (must be > 0)\n",
              part6 ? "PASS" : "FAIL", carried, GROUP, wrong, gone, carried_identity, gone_identity);
  failures += part6 ? 0 : 1;

  // Parts 7 / 8's pixel (1200, 675): a third of the way in, as (20, 20) was on the 64-pixel floor.
  constexpr uint32_t AT_X = WIDTH * 20 / 64;
  constexpr uint32_t AT_Y = HEIGHT * 20 / 64;
  constexpr uint32_t AT = (AT_Y * WIDTH) + AT_X;
  // 7. A light at a pixel's point (d = 0): light 0 at pixel AT's position, the others 2 m up. DiLight is 0 there (its
  // NaN direction meets max / saturate), so no NaN reaches the target or the reservoirs, with or without the target guard.
  // That pixel never picks light 0 and its slm light is finite and > 0, as every pixel's (light 0 lies in the floor's
  // plane, target 0 elsewhere). DiVisible's LIGHT_RAY_FLOOR is not reached: the ray origin is SurfaceOffset above the point.
  lights[0] = {positions[AT][0], positions[AT][1], positions[AT][2], 20.f};
  uint32_t at_light_bad = 0;
  uint32_t touched_bad = 0;
  {
    std::vector<RTXDI_PackedDIReservoir> initial;
    std::vector<RTXDI_PackedDIReservoir> shaded;
    std::vector<uint8_t> slm;
    std::vector<uint8_t> skin;
    CHECK(run(false, FRAMES + 4, DI_NO_TEMPORAL, &initial, &shaded, &slm, &skin));
    for (const auto* reservoirs : {&initial, &shaded}) {
      const RTXDI_PackedDIReservoir& reservoir = (*reservoirs)[place(AT_X, AT_Y)];
      if ((reservoir.lightData & LIGHT_VALID) == 0 || (reservoir.lightData & ~LIGHT_VALID) == 0 || !std::isfinite(reservoir.weight)) ++at_light_bad;
    }
    for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
      const double light = half(slm, pixel * 4);
      if (!(std::isfinite(light) && light > 0.0)) ++touched_bad;
    }
  }
  const bool part7 = at_light_bad == 0 && touched_bad == 0;
  std::printf("%s 7 a light at the pixel's point (d = 0): %u of its 2 reservoirs invalid, holding that light or a weight not finite; %u pixels "
              "with the slm light not finite and > 0\n",
              part7 ? "PASS" : "FAIL", at_light_bad, touched_bad);
  failures += part7 ? 0 : 1;

  // 8. Light 0 at pixel AT's ray origin: its position plus the half-float offset rt_di_initial stored (di_origin at
  // DiParity 1, the run's path_flags 0), added in f32 as rt_di_initial.hlsl adds it, so DiVisible's distance is 0 (inside
  // the light's sphere: its centre); its target is DiLight's at the point, SurfaceOffset below (> 0). The others 2 m up
  // again (part 7 moved light 0), that pixel's tile listing light 0 alone.
  for (uint32_t light = 0; light < LIGHTS; ++light) lights[light] = {1.6f, 2.f, 0.9f, 20.f};
  uint32_t origin_bad = 0;
  double origin_light = 0.0;
  {
    std::vector<RTXDI_PackedDIReservoir> initial;
    std::vector<RTXDI_PackedDIReservoir> shaded;
    std::vector<uint8_t> slm;
    std::vector<uint8_t> skin;
    CHECK(run(false, FRAMES + 5, DI_NO_TEMPORAL, &initial, &shaded, &slm, &skin));
    const std::vector<uint8_t> origins = read_texture(origin_textures[1].Get(), 8);
    for (uint32_t axis = 0; axis < 3; ++axis) lights[0][axis] = positions[AT][axis] + static_cast<float>(half(origins, (size_t{AT} * 4) + axis));
    tile_lists[(AT_Y / TILE) * TILES_X + (AT_X / TILE)] = {0u};
    CHECK(run(false, FRAMES + 6, DI_NO_TEMPORAL, &initial, &shaded, &slm, &skin));
    for (const auto* reservoirs : {&initial, &shaded}) {
      const RTXDI_PackedDIReservoir& reservoir = (*reservoirs)[place(AT_X, AT_Y)];
      if (reservoir.lightData != LIGHT_VALID || !(std::isfinite(reservoir.weight) && reservoir.weight > 0.f)) ++origin_bad;
    }
    origin_light = half(slm, size_t{AT} * 4);
  }
  const bool part8 = origin_bad == 0 && std::isfinite(origin_light) && origin_light > 0.0;
  std::printf("%s 8 a light at the pixel's ray origin (d = 0 for DiVisible): %u of its 2 reservoirs not light 0 with a finite W > 0; its slm "
              "light %.4f (must be finite and > 0; CONTROL 6c81d89c5's rt_di_surface.hlsli: 0)\n",
              part8 ? "PASS" : "FAIL", origin_bad, origin_light);
  failures += part8 ? 0 : 1;

  // Parts 9-22: a mutant's build must fail its part's check. The lights as in parts 1-3 again.
  const auto place_lights = [&] {
    for (uint32_t light = 0; light < LIGHTS; ++light) {
      lights[light] = {1.6f, 2.f, 0.9f, 20.f};
      colours[light] = {1.f, 1.f, 1.f, 1.f};
    }
  };
  place_lights();
  // 9 / 10. Every tile lists the lights 0 to `count` - 1, light 0 alone lit. The initial pass's (`shader`'s) reservoirs: how
  // many are not light 0's with W one of `weights`, and how many have the last of them.
  const auto initial_weights = [&](const Shader& shader, uint32_t count, std::span<const double> weights, uint32_t* wrong, uint32_t* last) {
    std::array<Pass, 1> pass;
    if (!make_pass(shader, &pass[0])) return false;
    for (auto& tile_list : tile_lists) {
      tile_list.resize(count);
      for (uint32_t light = 0; light < count; ++light) tile_list[light] = light;
    }
    for (uint32_t light = 1; light < count; ++light) colours[light] = {0.f, 0.f, 0.f, 1.f};
    if (!prepare(pass, false, FRAMES + 7, DI_NO_TEMPORAL) || !dispatch(&pass[0])) return false;
    place_lights();
    const std::vector<uint8_t> bytes = read_buffer(reservoirs.Get(), arrays().initialSamplingOutputBufferIndex * array_bytes, array_bytes);
    *wrong = 0;
    *last = 0;
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        RTXDI_PackedDIReservoir reservoir;
        std::memcpy(&reservoir, bytes.data() + (size_t{place(x, y)} * sizeof(reservoir)), sizeof(reservoir));
        const auto is = [&](double weight) { return std::abs(reservoir.weight - weight) <= 1e-4 * weight; };
        if (reservoir.lightData != LIGHT_VALID || std::ranges::none_of(weights, is)) ++*wrong;
        if (is(weights.back())) ++*last;
      }
    }
    return true;
  };
  constexpr double PIXELS = double{WIDTH} * HEIGHT;
  const Shader& initial_shader = shipped[0];
  uint32_t wrong_weights = 0;
  uint32_t last_weights = 0;
  uint32_t wrong_mutant = 0;
  uint32_t last_mutant = 0;
  Shader mutant = initial_shader;
  mutant.mutant = {L"rt_di_initial.hlsli", "(RTXDI_GetNextRandom(rng) + (float)candidate) / (float)tries", "RTXDI_GetNextRandom(rng)"};
  const std::array<double, 1> eight_weights = {1.0};
  CHECK(initial_weights(initial_shader, 8, eight_weights, &wrong_weights, &last_weights));
  CHECK(initial_weights(mutant, 8, eight_weights, &wrong_mutant, &last_mutant));
  const bool part9 = wrong_weights == 0 && wrong_mutant > 0;
  std::printf("%s 9 stratified picks: %u pixels whose W is not 1 with one lit light of eight; mutant (independent picks): %u (must be > 0)\n",
              part9 ? "PASS" : "FAIL", wrong_weights, wrong_mutant);
  failures += part9 ? 0 : 1;

  mutant.mutant = {L"rt_di_initial.hlsli", "const uint tries = parameters.numLocalLightSamples;", "const uint tries = 5u;"};
  const std::array<double, 2> five_weights = {0.625, 1.25};
  CHECK(initial_weights(initial_shader, 5, five_weights, &wrong_weights, &last_weights));
  CHECK(initial_weights(mutant, 5, five_weights, &wrong_mutant, &last_mutant));
  const double twice = last_weights / PIXELS;
  const bool part10 = wrong_weights == 0 && std::abs(twice - 0.6) <= 4.0 * std::sqrt(0.24 / PIXELS) && wrong_mutant > 0;
  std::printf("%s 10 eight candidates: %u pixels whose W is not 5 / 8 or 10 / 8 with one lit light of five, 10 / 8 at %.5f of them (0.6 within 4 "
              "standard errors); mutant (five candidates): %u (must be > 0)\n",
              part10 ? "PASS" : "FAIL", wrong_weights, twice, wrong_mutant);
  failures += part10 ? 0 : 1;

  // 11. Reservoirs full of an old pick (light 3, M 20, W 1000), the left half's light history another word than a DI
  // pixel's. Each pass alone, then its array's left half; a mutant leaves a pixel without a surface.
  {
    std::vector<uint32_t> no_di(size_t{WIDTH} * MASK_ROWS, 0u);
    for (uint32_t y = 0; y < HEIGHT; ++y) std::fill_n(no_di.begin() + (size_t{y} * WIDTH), WIDTH / 2, 1u);
    fill(history_textures[1].Get(), no_di.data(), 4);
    CHECK(execute());
    std::vector<RTXDI_PackedDIReservoir> old_picks(size_t{layout.reservoirArrayPitch} * ARRAYS,
                                                   {.lightData = LIGHT_VALID | 3u, .mVisibility = 20u << 18, .targetPdf = 1.f, .weight = 1000.f});
    struct Store {
      Shader shader;
      uint32_t array;
      const char* from;
      const char* to;
    };
    const std::array<Store, 3> stores = {{
        {shipped[0], arrays().initialSamplingOutputBufferIndex, "RTXDI_StoreDIReservoir(RTXDI_EmptyDIReservoir(), DiReservoirParameters(), id.xy, DI_INITIAL_ARRAY);", ""},
        {shipped[1], arrays().temporalResamplingOutputBufferIndex, "  RTXDI_StoreDIReservoir(", "  if (RAB_IsSurfaceValid(surface)) RTXDI_StoreDIReservoir("},
        {shipped[2], arrays().shadingInputBufferIndex, "  RTXDI_StoreDIReservoir(", "  if (RAB_IsSurfaceValid(surface)) RTXDI_StoreDIReservoir("},
    }};
    // The left half's reservoirs that are not empty, and the right half's that are.
    const auto kept_picks = [&](const Shader& shader, uint32_t array, uint32_t* kept, uint32_t* emptied) {
      std::array<Pass, 1> pass;
      if (!make_pass(shader, &pass[0]) || !load_history(old_picks) || !prepare(pass, false, FRAMES + 8, DI_HISTORY) || !dispatch(&pass[0])) return false;
      const std::vector<uint8_t> bytes = read_buffer(reservoirs.Get(), array * array_bytes, array_bytes);
      *kept = 0;
      *emptied = 0;
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          RTXDI_PackedDIReservoir reservoir;
          std::memcpy(&reservoir, bytes.data() + (size_t{place(x, y)} * sizeof(reservoir)), sizeof(reservoir));
          const bool empty = reservoir.lightData == 0 && reservoir.weight == 0.f && reservoir.mVisibility == 0;
          if (x < WIDTH / 2 && !empty) ++*kept;
          if (x >= WIDTH / 2 && empty) ++*emptied;
        }
      }
      return true;
    };
    bool part11 = true;
    std::string found;
    for (const Store& store : stores) {
      uint32_t kept = 0;
      uint32_t emptied = 0;
      uint32_t kept_mutant = 0;
      uint32_t emptied_mutant = 0;
      Shader changed = store.shader;
      changed.mutant = {store.shader.file, store.from, store.to};
      CHECK(kept_picks(store.shader, store.array, &kept, &emptied));
      CHECK(kept_picks(changed, store.array, &kept_mutant, &emptied_mutant));
      part11 = part11 && kept == 0 && emptied == 0 && kept_mutant > 0;
      found += std::format("{} {} old picks, {} DI pixels empty (mutant {});", std::string(store.shader.file.begin(), store.shader.file.end()), kept, emptied,
                           kept_mutant);
    }
    std::printf("%s 11 pixels without a DI surface: %s each must be 0 and 0 (mutant > 0)\n", part11 ? "PASS" : "FAIL", found.c_str());
    failures += part11 ? 0 : 1;
    fill(history_textures[1].Get(), zero_history.data(), 4);
    CHECK(execute());
  }

  // Parts 12-16's and 19's probes (di_probe.hlsl): `inputs`, two a thread, to one output a thread.
  // `camera_rows`: both traces' view projection, `last_rows` the last one's own, with it `jitter_words`, what neither holds of its picture's jitter;
  // `trace_step`: this trace's eye against the last one's (w 0: none). `eye`: the camera's place, which the positions are from (w 0: they are
  // from the map's origin).
  const auto probe = [&](const Shader& shader, const std::vector<Float4>& inputs, uint32_t flags, std::vector<Float4>* outputs, uint32_t di_flags = 0,
                         std::span<const Float4> camera_rows = {}, const Float4& trace_step = {}, std::span<const Float4> last_rows = {},
                         const Float4& jitter_words = {}, const std::map<std::string, Bound>& drawn_faces = {}, const Float4& eye = {}, ID3D12Resource* motion = nullptr) {
    Pass pass;
    if (!make_pass(shader, &pass)) return false;
    const size_t size = inputs.size() / 2 * sizeof(Float4);
    const ComPtr<ID3D12Resource> input = default_buffer(inputs.data(), inputs.size() * sizeof(Float4));
    const ComPtr<ID3D12Resource> output = default_buffer(nullptr, size);
    std::map<std::string, Bound> bound = {{"positions", {positions_texture.Get()}},
                                          {"ambient_positions", {last_positions_texture.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT}},
                                          {"sun", {sun_texture.Get()}},
                      {"render_motion", {motion}},
                                          {"probe_in", {input.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(inputs.size()), sizeof(Float4)}},
                                          {"probe_out", {output.Get(), DXGI_FORMAT_UNKNOWN, static_cast<UINT>(inputs.size() / 2), sizeof(Float4)}}};
    bound.insert(drawn_faces.begin(), drawn_faces.end());
    bind_pass(&pass, bound);
    set_constants(&pass, 1, di_flags, flags);
    if (eye[3] != 0.f) set_bytes(&pass, "Paths", "eye", eye.data(), sizeof(eye));
    if (!camera_rows.empty()) {
      set_bytes(&pass, "Paths", "view_projection", camera_rows.data(), camera_rows.size_bytes());
      set_bytes(&pass, "Paths", "previous_view_projection", (last_rows.empty() ? camera_rows : last_rows).data(), camera_rows.size_bytes());
      if (!last_rows.empty()) set_bytes(&pass, "Paths", "jitter_words", jitter_words.data(), sizeof(jitter_words));
    }
    if (trace_step[3] != 0.f) {
      set_bytes(&pass, "Paths", "trace_step", trace_step.data(), sizeof(trace_step));
    }
    if (!dispatch(&pass, static_cast<UINT>((inputs.size() / 2 + 63) / 64), 1)) return false;
    const std::vector<uint8_t> bytes = read_buffer(output.Get(), 0, size);
    outputs->resize(inputs.size() / 2);
    std::memcpy(outputs->data(), bytes.data(), size);
    return true;
  };
  const auto probe_shader = [](std::vector<std::wstring> defines) {
    defines.emplace_back(L"PATH_DI");
    return Shader{.file = L"..\\..\\..\\..\\test\\tw_rt_di\\di_probe.hlsl", .defines = std::move(defines)};
  };
  constexpr const char* REACH_TEST = "if (outside >= reach) return 0.f;";

  // 12. Two lights of reach 10 (0 smooth, 1 linear) against volumes of five radii at 0 to 25 m.
  {
    constexpr double REACH = 10.0;
    lights[0] = lights[1] = {3.f, 2.f, 1.f, static_cast<float>(REACH)};
    colours[0] = colours[1] = {1.f, 1.f, 1.f, 1.f};
    kinds[0] = 1u << 8;
    std::vector<Float4> volumes;
    std::vector<double> means;  // the volume's points' mean distance from the light, sampled
    std::uniform_real_distribution<double> unit(-1.0, 1.0);
    for (const float radius : {0.5f, 1.f, 2.f, 4.f, 8.f}) {
      std::vector<std::array<double, 3>> ball;
      while (ball.size() < 40000) {
        const std::array<double, 3> at = {unit(random), unit(random), unit(random)};
        if ((at[0] * at[0]) + (at[1] * at[1]) + (at[2] * at[2]) <= 1.0) ball.push_back(at);
      }
      for (uint32_t step = 0; step <= 100; ++step) {
        const float distance = 0.25f * static_cast<float>(step);
        double sum = 0.0;
        for (const auto& at : ball) sum += std::hypot(distance + (at[0] * radius), at[1] * radius, at[2] * radius);
        for (const float light : {0.f, 1.f}) {
          volumes.push_back({3.f + distance, 2.f, 1.f, radius});
          volumes.push_back({light, 0.f, 0.f, 0.f});
          means.push_back(sum / static_cast<double>(ball.size()));
        }
      }
    }
    struct Weights {
      uint32_t left_out = 0;   // volumes with a reached reader of weight 0
      uint32_t beyond = 0;     // unreached ones of another
      uint32_t off_mean = 0;   // a weight not the falloff at the mean distance (within 3 % of the radius)
      uint32_t over = 0;       // the light's most in the volume over 4 (2) times the weight
      uint32_t compared = 0;
    };
    const auto weigh = [&](const Shader& shader, Weights* found) {
      std::vector<Float4> weights;
      if (!probe(shader, volumes, RECONSTRUCTED, &weights)) return false;
      *found = {};
      for (size_t at = 0; at < weights.size(); ++at) {
        const double distance = volumes[at * 2][0] - 3.0;
        const double radius = volumes[at * 2][3];
        const bool linear = volumes[(at * 2) + 1][0] != 0.f;
        const double weight = weights[at][0];
        const double inside = std::max(distance - radius, 0.0);
        const double outside = std::max(distance - (4.3 * radius), 0.0);
        if (outside >= REACH) {
          found->beyond += (weight != 0.0) ? 1 : 0;
          continue;
        }
        found->left_out += (weight > 0.0) ? 0 : 1;
        if (inside >= REACH) continue;
        const double most = 1.0 - (inside / REACH);
        found->over += ((linear ? most : most * most) > (linear ? 2.0 : 4.0) * weight * 1.0001) ? 1 : 0;
        if (means[at] + (0.05 * radius) > std::min(0.5 * (inside + REACH), std::lerp(REACH, outside, 0.0625))) continue;
        ++found->compared;
        const double at_distance = REACH * (1.0 - (linear ? weight : std::sqrt(weight)));
        found->off_mean += (std::abs(at_distance - means[at]) <= 0.03 * radius) ? 0 : 1;
      }
      return true;
    };
    Weights weights;
    Weights nearest_point;
    Weights centre_reach;
    Weights volume_reach;
    const Shader volume = probe_shader({L"PROBE_VOLUME"});
    CHECK(weigh(volume, &weights));
    CHECK(weigh(with_mutant(volume, BRIDGE, "const float average = light_distance + radius * radius * radius / (spread * spread);", "const float average = inside;"),
                &nearest_point));
    CHECK(weigh(with_mutant(volume, BRIDGE, REACH_TEST, "if (light_distance >= reach) return 0.f;"), &centre_reach));
    CHECK(weigh(with_mutant(volume, BRIDGE, REACH_TEST, "if (inside >= reach) return 0.f;"), &volume_reach));
    const bool part12 = weights.left_out == 0 && weights.beyond == 0 && weights.off_mean == 0 && weights.over == 0 && weights.compared > 0
                        && nearest_point.off_mean > 0 && centre_reach.left_out > volume_reach.left_out && volume_reach.left_out > 0;
    std::printf("%s 12 a cell's light weights: %u of %zu volumes left out, %u weighed out of reach, %u of %u off the falloff at their mean distance, %u "
                "whose light passes the bound; mutants: the nearest point %u off, the centre's reach %u left out, the volume's %u (each must be > 0)\n",
                part12 ? "PASS" : "FAIL", weights.left_out, means.size(), weights.beyond, weights.off_mean, weights.compared, weights.over,
                nearest_point.off_mean, centre_reach.left_out, volume_reach.left_out);
    failures += part12 ? 0 : 1;
    kinds[0] = 0u;
  }

  // 13. Light 0's sphere (0.1 m) seen from five distances, 2^16 points each.
  {
    constexpr size_t POINTS = 65536;
    constexpr double RADIUS = 0.1;
    constexpr std::array<float, 5> DISTANCES = {0.05f, 0.15f, 0.5f, 2.f, 8.f};
    lights[0] = {1.f, 10.f, -2.f, 20.f};
    std::vector<Float4> points;
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    const std::array<double, 3> toward = {0.6, -0.64, 0.48};
    for (const float distance : DISTANCES) {
      for (size_t point = 0; point < POINTS; ++point) {
        points.push_back({static_cast<float>(1.0 + (toward[0] * distance)), static_cast<float>(10.0 + (toward[1] * distance)),
                          static_cast<float>(-2.0 + (toward[2] * distance)), unit(random)});
        points.push_back({0.f, unit(random), 0.f, 0.f});
      }
    }
    // Points not where they belong, sets not even over the solid angle, and pdfs not one over it.
    const auto place_points = [&](const Shader& shader, uint32_t flags, uint32_t* misplaced, uint32_t* uneven, uint32_t* wrong_pdf) {
      std::vector<Float4> samples;
      if (!probe(shader, points, flags, &samples)) return false;
      *misplaced = 0;
      *uneven = 0;
      *wrong_pdf = 0;
      for (size_t set = 0; set < DISTANCES.size(); ++set) {
        const double distance = DISTANCES[set];
        const bool sphere = distance > RADIUS && flags != 0;
        const double least = sphere ? std::sqrt(1.0 - (RADIUS * RADIUS / (distance * distance))) : 0.0;
        const double from_axis = RADIUS * RADIUS / (distance * distance) / (1.0 + least);  // 1 - least, without cancellation
        std::array<double, 4> sums = {};
        for (size_t point = set * POINTS; point < (set + 1) * POINTS; ++point) {
          const Float4& sample = samples[point];
          const std::array<double, 3> offset = {sample[0] - 1.0, sample[1] - 10.0, sample[2] + 2.0};
          const double from_centre = std::hypot(offset[0], offset[1], offset[2]);
          if (!sphere) {
            *misplaced += (from_centre == 0.0) ? 0 : 1;
            *wrong_pdf += (sample[3] == 1.f) ? 0 : 1;
            continue;
          }
          std::array<double, 3> direction = {};
          for (size_t axis = 0; axis < 3; ++axis) direction[axis] = sample[axis] - points[point * 2][axis];
          const double length = std::hypot(direction[0], direction[1], direction[2]);
          const bool on_near_side = std::abs(from_centre - RADIUS) <= 2e-4 && length <= std::sqrt((distance * distance) - (RADIUS * RADIUS)) + 0.005;
          *misplaced += on_near_side ? 0 : 1;
          *wrong_pdf += (std::abs((sample[3] * 2.0 * std::numbers::pi * from_axis) - 1.0) <= 0.01) ? 0 : 1;
          // The direction's part across the axis (toward the centre: -toward), its angle there.
          const double along = -((direction[0] * toward[0]) + (direction[1] * toward[1]) + (direction[2] * toward[2])) / length;
          std::array<double, 3> across = {};
          for (size_t axis = 0; axis < 3; ++axis) across[axis] = (direction[axis] / length) + (along * toward[axis]);
          const double sine = std::hypot(across[0], across[1], across[2]);
          const double share = 1.0 - (sine * sine / (1.0 + along) / from_axis);  // (cosine - least) / (1 - least): even in 0-1
          // The axis's two sides, of unit length: (0.8, 0.48, -0.36) and (0, -0.6, -0.8) with toward (0.6, -0.64, 0.48).
          sums[0] += share;
          sums[1] += share * share;
          sums[2] += ((across[0] * 0.8) + (across[1] * 0.48) - (across[2] * 0.36)) / std::max(sine, 1e-12);
          sums[3] += ((across[1] * -0.6) + (across[2] * -0.8)) / std::max(sine, 1e-12);
        }
        if (!sphere) continue;
        const double error = 5.0 / std::sqrt(static_cast<double>(POINTS));  // 5 standard errors by each quantity's deviation
        const bool even = std::abs((sums[0] / POINTS) - 0.5) <= error * std::sqrt(1.0 / 12.0) + 1e-3
                          && std::abs((sums[1] / POINTS) - (1.0 / 3.0)) <= error * std::sqrt(4.0 / 45.0) + 1e-3
                          && std::abs(sums[2] / POINTS) <= error * std::sqrt(0.5) && std::abs(sums[3] / POINTS) <= error * std::sqrt(0.5);
        *uneven += even ? 0 : 1;
      }
      return true;
    };
    const Shader sphere = probe_shader({L"PROBE_SPHERE"});
    std::array<uint32_t, 3> lit = {};
    std::array<uint32_t, 3> centre = {};
    std::array<uint32_t, 3> disk = {};
    std::array<uint32_t, 3> uneven = {};
    CHECK(place_points(sphere, RECONSTRUCTED, &lit[0], &lit[1], &lit[2]));
    CHECK(place_points(sphere, 0, &centre[0], &centre[1], &centre[2]));
    constexpr const wchar_t* LIGHT_POINT = L"rt_light_point.hlsli";
    CHECK(place_points(with_mutant(sphere, LIGHT_POINT,
                                   "return origin + direction * (center_distance * cosine - sqrt(max(radius_squared - distance_squared * sine_squared, 0.f)));",
                                   "return center + DiskPoint(axis, radius, random);"),
                       RECONSTRUCTED, &disk[0], &disk[1], &disk[2]));
    CHECK(place_points(with_mutant(sphere, LIGHT_POINT, "edge_share * (1.f - random.y)", "edge_share * (1.f - random.y * random.y)"), RECONSTRUCTED, &uneven[0], &uneven[1],
                       &uneven[2]));
    const bool part13 = lit == std::array<uint32_t, 3>{} && centre == std::array<uint32_t, 3>{} && disk[0] > 0 && uneven[1] > 0;
    std::printf("%s 13 the lights' spheres: %u points off their near side, %u of 4 distances uneven, %u pdfs wrong; without Ray Reconstruction %u off "
                "the centre, %u pdfs wrong; mutants: a disk %u off, an uneven draw %u distances (each must be > 0)\n",
                part13 ? "PASS" : "FAIL", lit[0], lit[1], lit[2], centre[0], centre[2], disk[0], uneven[1]);
    failures += part13 ? 0 : 1;
  }

  // 14. Random pairs of light surfaces, near one another half of the time.
  {
    std::vector<Float4> pairs;
    std::uniform_int_distribution<int> byte(0, 255);
    std::uniform_int_distribution<int> near_byte(-90, 90);
    for (uint32_t pair = 0; pair < 65536; ++pair) {
      std::array<std::array<uint32_t, 4>, 2> texels = {};
      const bool alike = (pair & 1) != 0;
      for (uint32_t word = 0; word < 3; ++word) {
        for (uint32_t lane = 0; lane < 4; ++lane) {
          const int first = byte(random);
          const int second = alike ? std::clamp(first + near_byte(random), 0, 255) : byte(random);
          texels[0][word] |= static_cast<uint32_t>(first) << (lane * 8);
          texels[1][word] |= static_cast<uint32_t>(second) << (lane * 8);
        }
      }
      texels[0][3] = ((pair & 2) != 0) ? 1u : 3u;
      texels[1][3] = (pair % 8 < 6) ? texels[0][3] : 4u - texels[0][3];
      for (const auto& texel : texels) pairs.push_back(std::bit_cast<Float4>(texel));
    }
    const auto channel = [](uint32_t word, uint32_t lane) { return ((word >> (lane * 8)) & 0xFFu) / 255.0; };
    const auto luminance = [](double red, double green, double blue) { return (0.2126 * red) + (0.7152 * green) + (0.0722 * blue); };
    // Pairs told otherwise than RTXPT's tests on the light shaders' own reads (none within 1e-5 of a limit), and the alike.
    const auto compare = [&](const Shader& shader, uint32_t* differ, uint32_t* similar) {
      std::vector<Float4> results;
      if (!probe(shader, pairs, RECONSTRUCTED, &results)) return false;
      *differ = 0;
      *similar = 0;
      for (size_t pair = 0; pair < results.size(); ++pair) {
        std::array<double, 2> roughness = {};
        std::array<double, 2> specular = {};
        std::array<double, 2> albedo = {};
        std::array<uint32_t, 2> model = {};
        for (size_t side = 0; side < 2; ++side) {
          const auto texel = std::bit_cast<std::array<uint32_t, 4>>(pairs[(pair * 2) + side]);
          const std::array<double, 3> base = {channel(texel[1], 0), channel(texel[1], 1), channel(texel[1], 2)};
          model[side] = texel[3];
          // 1 - the gloss as its map stores it: the G-buffer has what the map's sRGB view reads (R-3030).
          const double gloss = channel(texel[0], 3);
          roughness[side] = 1.0 - ((gloss <= 0.0031308) ? (12.92 * gloss) : ((1.055 * std::pow(gloss, 1.0 / 2.4)) - 0.055));
          const bool slm = model[side] == 1u;
          specular[side] = channel(texel[1], 3) * (slm ? luminance(channel(texel[2], 0), channel(texel[2], 1), channel(texel[2], 2)) : 1.0);
          albedo[side] = slm ? luminance(base[0] * base[0], base[1] * base[1], base[2] * base[2]) : luminance(base[0], base[1], base[2]);
        }
        const std::array<double, 3> margins = {(0.5 * std::max(roughness[0], roughness[1])) - std::abs(roughness[0] - roughness[1]),
                                               0.25 - std::abs(specular[0] - specular[1]), 0.25 - std::abs(albedo[0] - albedo[1])};
        if (std::ranges::any_of(margins, [](double margin) { return std::abs(margin) < 1e-5; })) continue;
        const bool alike = model[0] == model[1] && std::ranges::all_of(margins, [](double margin) { return margin > 0.0; });
        *similar += alike ? 1 : 0;
        *differ += (alike == (results[pair][0] != 0.f)) ? 0 : 1;
      }
      return true;
    };
    const Shader materials = probe_shader({L"PROBE_MATERIALS"});
    uint32_t differ = 0;
    uint32_t similar = 0;
    CHECK(compare(materials, &differ, &similar));
    std::array<uint32_t, 5> mutants = {};
    const std::array<std::pair<const char*, const char*>, 5> left_out = {{{"a.model == b.model", "true"},
                                                                         {"RTXDI_CompareRelativeDifference(a.roughness, b.roughness, 0.5f)", "true"},
                                                                         {"abs(a.specular - b.specular) <= 0.25f", "true"},
                                                                         {"abs(a.albedo - b.albedo) <= 0.25f", "true"},
                                                                         {"GlossRoughness((float)(surface.texel.x >> 24u) / 255.f)", "1.f - (float)(surface.texel.x >> 24u) / 255.f"}}};
    for (size_t at = 0; at < left_out.size(); ++at) {
      uint32_t ignored = 0;
      CHECK(compare(with_mutant(materials, BRIDGE, left_out[at].first, left_out[at].second), &mutants[at], &ignored));
    }
    const bool part14 = differ == 0 && similar > 3000 && std::ranges::all_of(mutants, [](uint32_t count) { return count > 0; });
    std::printf("%s 14 similar materials: %u of 65536 pairs told otherwise than RTXPT's tests (%u alike); mutants without the model's, the roughness's, the "
                "specular's, the albedo's test: %u, %u, %u, %u; with the roughness 1 - the gloss as the G-buffer holds it: %u (each must be > 0)\n",
                part14 ? "PASS" : "FAIL", differ, similar, mutants[0], mutants[1], mutants[2], mutants[3], mutants[4]);
    failures += part14 ? 0 : 1;
  }

  // 15. Light 0 two metres over the floor; the current / previous surface a metre over it or under it (its rays blocked).
  {
    lights[0] = {0.f, 2.f, 0.f, 20.f};
    std::vector<Float4> surfaces;
    for (const float current : {1.f, -1.f}) {
      for (const float before : {1.f, -1.f}) {
        surfaces.push_back({0.3f, current, 0.2f, 0.f});
        surfaces.push_back({0.5f, before, 0.1f, 0.f});
      }
    }
    std::vector<Float4> seen;
    std::vector<Float4> seen_mutant;
    CHECK(probe(probe_shader({L"PROBE_BIAS_RAY", L"DI_CONSERVATIVE"}), surfaces, RECONSTRUCTED, &seen));
    CHECK(probe(probe_shader({L"PROBE_BIAS_RAY", L"CONTROL_DI_BIAS_RAY_CURRENT"}), surfaces, RECONSTRUCTED, &seen_mutant));
    const auto by = [](const std::vector<Float4>& results, std::array<float, 4> expected) {
      return results[0][0] == expected[0] && results[1][0] == expected[1] && results[2][0] == expected[2] && results[3][0] == expected[3];
    };
    const bool part15 = by(seen, {1.f, 0.f, 1.f, 0.f}) && by(seen_mutant, {1.f, 1.f, 0.f, 0.f});
    std::printf("%s 15 the temporal bias ray: over / over %g, over / under %g, under / over %g, under / under %g (current / previous surface: 1, 0, 1, 0); "
                "mutant (the current surface's) %g, %g, %g, %g (1, 1, 0, 0)\n",
                part15 ? "PASS" : "FAIL", seen[0][0], seen[1][0], seen[2][0], seen[3][0], seen_mutant[0][0], seen_mutant[1][0], seen_mutant[2][0], seen_mutant[3][0]);
    failures += part15 ? 0 : 1;
  }

  // 16. DiSpatialParameters against the library's settings (ReSTIRDI.cpp:74-89), ray traced, with RTXPT's target history,
  // the temporal pass's longest (SpatialResampling.hlsl:46-55), which is RTX Remix's.
  {
    const auto settings = [&](std::vector<std::wstring> defines, float neighbours, ReSTIRDI_SpatialSamplingMode mode, bool* same, std::string* found) {
      defines.emplace_back(L"PROBE_PARAMETERS");
      std::vector<Float4> values;
      if (!probe(probe_shader(std::move(defines)), std::vector<Float4>(6), RECONSTRUCTED, &values)) return false;
      const std::array<Float4, 3> expected = {{{neighbours, 8.f, static_cast<float>(HISTORY_FRAMES), 0.f},
                                               {static_cast<float>(mode), static_cast<float>(ReSTIRDI_SpatialBiasCorrectionMode::Raytraced), 1.f,
                                                static_cast<float>(HISTORY_FRAMES)},
                                               {32.f, 0.1f, 0.5f, 0.f}}};
      *same = std::equal(expected.begin(), expected.end(), values.begin());
      *found = std::format("{} neighbours (boost {} to M {}), naive ones discounted {}, mode {}", values[0][0], values[0][1], values[0][2], values[0][3], values[1][0]);
      return true;
    };
    bool plain = false;
    bool stratified = false;
    std::string plain_values;
    std::string stratified_values;
    CHECK(settings({L"DI_OFFSETS_LOW_DISCREPANCY"}, 1.f, ReSTIRDI_SpatialSamplingMode::LowDiscrepancy, &plain, &plain_values));
    CHECK(settings({}, 2.f, ReSTIRDI_SpatialSamplingMode::StratifiedLowDiscrepancy, &stratified, &stratified_values));
    uint32_t passing_mutants = 0;
    for (const wchar_t* control : {L"CONTROL_DI_TARGET_HISTORY_0", L"CONTROL_DI_TARGET_HISTORY_20", L"CONTROL_DI_DISCOUNT_NAIVE"}) {
      bool same = false;
      std::string ignored;
      CHECK(settings({control}, 2.f, ReSTIRDI_SpatialSamplingMode::StratifiedLowDiscrepancy, &same, &ignored));
      passing_mutants += same ? 1 : 0;
    }
    const bool stratified_table =
        text_of(helper + "rt_d3d12.hpp").find("UploadNeighborOffsets(list, di_offsets_.Get(), ReSTIRDI_SpatialSamplingMode::StratifiedLowDiscrepancy)")
        != std::string::npos;
    const bool stratified_mode = std::ranges::find(shipped[2].defines, L"DI_OFFSETS_LOW_DISCREPANCY") == shipped[2].defines.end();
    const bool part16 = plain && stratified && passing_mutants == 0 && stratified_table && stratified_mode;
    std::printf("%s 16 the spatial reuse's settings: %s; the test arm %s; mutants that pass: %u of 3 (must be 0); the stratified table uploaded %d, its mode "
                "built %d (both 1)\n",
                part16 ? "PASS" : "FAIL", stratified_values.c_str(), plain_values.c_str(), passing_mutants, stratified_table ? 1 : 0, stratified_mode ? 1 : 0);
    failures += part16 ? 0 : 1;
  }

  // The torches' powers' four passes (rt_light_pdf.hlsl) and what they write: light_pdf, 256 x 128 with 9 MIPs, and the power tiles
  // at regir_cells' start (rt_d3d12.hpp LIGHT_PDF_*, LIGHT_POWER_TILE*).
  constexpr uint32_t TILE_PICKS = 1024 * 128;
  constexpr UINT POWER_MIPS = 9;
  constexpr UINT LARGE_MIPS = 5;
  ComPtr<ID3D12Resource> powers;
  {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = 256, .Height = 128, .DepthOrArraySize = 1,
                                      .MipLevels = POWER_MIPS, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    CHECK(SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&powers))));
  }
  const auto bind_powers = [&](std::map<std::string, Bound> bound) {
    bound["light_pdf"] = {.resource = powers.Get(), .format = DXGI_FORMAT_R32_FLOAT, .mips = POWER_MIPS};
    for (UINT mip = 0; mip < POWER_MIPS; ++mip) {
      bound[(mip < LARGE_MIPS) ? std::format("light_pdf_mips[{}]", mip) : std::format("light_pdf_mips_small[{}]", mip - LARGE_MIPS)] = {.resource = powers.Get(), .format = DXGI_FORMAT_R32_FLOAT, .mip = mip};
    }
    return bound;
  };
  const Shader powers_shader = {.file = L"rt_light_pdf.hlsl", .defines = {}};
  const Shader large_mips_shader = {.file = L"rt_light_pdf.hlsl", .defines = {L"LIGHT_POWER_MIPS=0"}};
  const Shader small_mips_shader = {.file = L"rt_light_pdf.hlsl", .defines = {L"LIGHT_POWER_MIPS=5"}};
  const Shader tiles_shader = {.file = L"rt_light_pdf.hlsl", .defines = {L"LIGHT_POWER_TILES"}};
  // The four's groups (rt_d3d12.hpp BuildTorchCells).
  constexpr std::array<std::array<UINT, 2>, 4> POWER_GROUPS = {{{32, 16}, {8, 4}, {1, 1}, {4, 128}}};
  constexpr const char* TORCH_POWER = " * torch.place.w * torch.place.w";
  std::uniform_real_distribution<float> even(0.f, 1.f);

  // 18. Random torches, every fifth dark, every third linear.
  {
    struct Powers {
      uint32_t wrong_texels = 0;
      uint32_t wrong_weights = 0;
      double z = 0.0;
    };
    const ComPtr<ID3D12Resource> tiles = default_buffer(nullptr, size_t{TILE_PICKS} * 8);
    // The first `count` of `torches`; `small_first`: MIPs 6 to 8 before 1 to 5.
    std::vector<ListedTorch> torches(LISTED_ROOM);
    std::vector<double> power(LISTED_ROOM);
    for (uint32_t light = 0; light < LISTED_ROOM; ++light) {
      ListedTorch& torch = torches[light];
      torch = {.reach = 8.f + (17.f * even(random)), .kind = (light % 3 == 0) ? 1u : 0u};
      if (light % 5 != 4) torch.colour = {3.f * even(random), 3.f * even(random), 3.f * even(random)};
      power[light] = ((0.2126 * torch.colour[0]) + (0.7152 * torch.colour[1]) + (0.0722 * torch.colour[2])) * std::pow(double{torch.reach}, 2.0)
                     * (torch.kind == 1u ? 2.5 : 1.0);
    }
    // A torch's texel (the Z curve): its even bits x, its odd ones y.
    const auto texel_of = [](uint32_t index) {
      std::array<uint32_t, 2> texel = {};
      for (uint32_t bit = 0; bit < 16; ++bit) texel[bit & 1] |= ((index >> bit) & 1u) << (bit >> 1);
      return texel;
    };
    const auto measure = [&](const Shader& shader, uint32_t count, bool small_first, Powers* found) {
      std::array<Pass, 4> steps;
      const std::array<const Shader*, 4> shaders = {&shader, &large_mips_shader, &small_mips_shader, &tiles_shader};
      whole.assign(torches.begin(), torches.begin() + count);
      write_list(whole, {});
      for (size_t step = 0; step < steps.size(); ++step) {
        if (!make_pass(*shaders[step], &steps[step])) return false;
        bind_pass(&steps[step], bind_powers({{"regir_cells", {tiles.Get(), DXGI_FORMAT_R32G32_UINT, TILE_PICKS}}}));
        set_constants(&steps[step], 1, 0, RECONSTRUCTED);
      }
      whole.clear();
      for (const size_t step : small_first ? std::array<size_t, 4>{0, 2, 1, 3} : std::array<size_t, 4>{0, 1, 2, 3}) {
        if (!dispatch(&steps[step], POWER_GROUPS[step][0], POWER_GROUPS[step][1])) return false;
      }
      *found = {};
      const double total = std::accumulate(power.begin(), power.begin() + count, 0.0);
      for (UINT mip = 0; mip < POWER_MIPS; ++mip) {
        ComPtr<ID3D12Resource> readback = buffer(1024 * 128, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
        const D3D12_TEXTURE_COPY_LOCATION to = {
            .pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
            .PlacedFootprint = {.Footprint = {.Format = DXGI_FORMAT_R32_FLOAT, .Width = 256u >> mip, .Height = std::max(128u >> mip, 1u), .Depth = 1, .RowPitch = 1024}}};
        const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = powers.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = mip};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        if (!execute()) return false;
        const uint8_t* mapped = nullptr;
        readback->Map(0, nullptr, const_cast<void**>(reinterpret_cast<const void**>(&mapped)));
        const uint32_t below = 1u << (2 * mip);
        for (uint32_t index = 0; index * below < LISTED_ROOM; ++index) {
          const auto [x, y] = texel_of(index);
          const uint32_t first = std::min(index * below, count);
          const double mean = std::accumulate(power.begin() + first, power.begin() + std::min(first + below, count), 0.0) / below;
          float texel = 0.f;
          std::memcpy(&texel, mapped + (size_t{y} * 1024) + (size_t{x} * 4), 4);
          found->wrong_texels += (std::abs(texel - mean) <= 1e-4 * mean) ? 0 : 1;
        }
        readback->Unmap(0, nullptr);
      }
      const std::vector<uint8_t> bytes = read_buffer(tiles.Get(), 0, size_t{TILE_PICKS} * 8);
      std::vector<double> picked(count);
      for (uint32_t pick = 0; pick < TILE_PICKS; ++pick) {
        std::array<uint32_t, 2> slot = {};
        std::memcpy(slot.data(), bytes.data() + (size_t{pick} * 8), 8);
        const double weight = std::bit_cast<float>(slot[1]);
        const bool right = slot[0] < count && power[slot[0]] > 0.0 && std::abs((weight * power[slot[0]] / total) - 1.0) <= 1e-4;
        found->wrong_weights += right ? 0 : 1;
        if (slot[0] < count) picked[slot[0]] += 1.0;
      }
      // Chi-square, the torches of fewer than five picks expected in groups that reach five.
      double chi_square = 0.0;
      double freedom = -1.0;
      double group_expected = 0.0;
      double group_picked = 0.0;
      for (uint32_t light = 0; light < count; ++light) {
        group_expected += TILE_PICKS * power[light] / total;
        group_picked += picked[light];
        if (group_expected < 5.0) continue;
        chi_square += (group_picked - group_expected) * (group_picked - group_expected) / group_expected;
        freedom += 1.0;
        group_expected = group_picked = 0.0;
      }
      if (freedom > 0.0) found->z = (chi_square - freedom) / std::sqrt(2.0 * freedom);
      return true;
    };
    bool part18 = true;
    std::string counts;
    for (const uint32_t count : {1u, 128u, 129u, 9576u, LISTED_ROOM}) {
      Powers now;
      CHECK(measure(powers_shader, count, false, &now));
      part18 = part18 && now.wrong_texels == 0 && now.wrong_weights == 0 && std::abs(now.z) <= 4.0;
      counts += std::format(" {}: {} texels of 9 MIPs wrong, {} of {} picks without one over their torch's share, z {:.2f};", count, now.wrong_texels, now.wrong_weights,
                            TILE_PICKS, now.z);
    }
    Powers no_reach;
    Powers column_off;
    Powers small_first;
    CHECK(measure(with_mutant(powers_shader, L"rt_light_pdf.hlsl", TORCH_POWER, ""), 9576, false, &no_reach));
    CHECK(measure(with_mutant(powers_shader, L"rt_light_pdf.hlsl", "RTXDI_ZCurveToLinearIndex(id.xy)", "RTXDI_ZCurveToLinearIndex(id.xy + uint2(1u, 0u))"), 128, false,
                  &column_off));
    CHECK(measure(powers_shader, 9576, true, &small_first));
    part18 = part18 && no_reach.wrong_texels > 0 && std::abs(no_reach.z) > 4.0 && column_off.wrong_texels > 0 && small_first.wrong_texels > 0;
    std::printf("%s 18 the torches' powers:%s mutants: no reach %u texels, z %.1f; a column off %u texels; the small MIPs first %u texels (each must be > 0, z past 4)\n",
                part18 ? "PASS" : "FAIL", counts.c_str(), no_reach.wrong_texels, no_reach.z, column_off.wrong_texels, small_first.wrong_texels);
    failures += part18 ? 0 : 1;
  }

  // Parts 19 and 20: the lights far off to a side (no highlight on the floor), so that a permuted history pixel is lit as
  // its reader is (else its W moves with the two pixels' light).
  const auto place_far_lights = [&] {
    place_lights();
    for (uint32_t light = 0; light < LIGHTS; ++light) lights[light] = {3000.f, 1000.f, 0.9f, 8000.f};
  };

  // 19. The last trace's lights read back, then one light twice as bright as it was.
  constexpr const wchar_t* SURFACE = L"rt_di_surface.hlsli";
  {
    std::vector<Float4> asked;
    std::vector<Float4> expected;
    for (uint32_t light = 0; light < 128; ++light) {
      lights[light] = {even(random), even(random), even(random), even(random)};
      colours[light] = {even(random), even(random), even(random), 1.f};
      const uint32_t kind = random() & 1u;
      kinds[light >> 2] = (kinds[light >> 2] & ~(0xFFu << ((light & 3) * 8))) | (kind << ((light & 3) * 8));
      for (uint32_t part = 0; part < 2; ++part) {
        asked.push_back({static_cast<float>(light), static_cast<float>(part), 0.f, 0.f});
        asked.push_back({});
      }
      expected.push_back(lights[light]);
      expected.push_back({colours[light][0], colours[light][1], colours[light][2], static_cast<float>(kind)});
    }
    keep_lights();
    lights = {};  // this trace's others
    colours = {};
    kinds = {};
    const auto unlike = [&](const Shader& shader, uint32_t* count) {
      std::vector<Float4> read;
      if (!probe(shader, asked, RECONSTRUCTED, &read)) return false;
      *count = 0;
      for (size_t at = 0; at < read.size(); ++at) *count += (read[at] == expected[at]) ? 0 : 1;
      return true;
    };
    uint32_t misread = 0;
    uint32_t misread_mutant = 0;
    CHECK(unlike(probe_shader({L"PROBE_LAST_LIGHT"}), &misread));
    CHECK(unlike(with_mutant(probe_shader({L"PROBE_LAST_LIGHT"}), L"rt_scene.hlsli", "(last ? LISTED_ROOM - listed_first : listed_first)", "listed_first"),
                 &misread_mutant));

    place_far_lights();
    for (auto& tile_list : tile_lists) tile_list = {0u};
    keep_lights();
    for (uint32_t light = 0; light < LIGHTS; ++light) {
      colours[light] = {2.f, 2.f, 2.f, 1.f};
      previous[light >> 2] = (previous[light >> 2] & ~(0xFFu << ((light & 3) * 8))) | (light << ((light & 3) * 8));
    }
    // The last trace's surfaces this trace's (parts 4 and 6 have them out of the lights' reach), and their ray origins,
    // where the temporal bias ray starts: a run's, moved to the last trace's set (the runs' path_flags 0 write set 1 alone).
    fill(last_positions_texture.Get(), positions.data(), 16);
    CHECK(execute());
    {
      std::vector<RTXDI_PackedDIReservoir> initial;
      std::vector<RTXDI_PackedDIReservoir> shaded;
      std::vector<uint8_t> slm;
      std::vector<uint8_t> skin;
      CHECK(run(false, FRAMES + 9, DI_NO_TEMPORAL | DI_NO_SPATIAL, &initial, &shaded, &slm, &skin));
      std::swap(origin_textures[0], origin_textures[1]);
    }
    const std::vector<RTXDI_PackedDIReservoir> kept(size_t{layout.reservoirArrayPitch} * ARRAYS,
                                                    {.lightData = LIGHT_VALID, .mVisibility = 20u << 18, .targetPdf = 1.f, .weight = 1.f});
    struct Weights {
      uint32_t wrong = 0;
      double second = 0.0;  // of the pixels, W OWN_PICK
      double mean = 0.0;
    };
    // One light, its target 2 now and 1 in the last trace: the summed weights 2 (H + 1) over the target 2, times the pick's
    // own target (the history's 1, this trace's 2) over the balance heuristic's 2 + H.
    constexpr double HISTORY_PICK = (HISTORY_FRAMES + 1.0) / (HISTORY_FRAMES + 2.0);
    constexpr double OWN_PICK = 2.0 * HISTORY_PICK;
    constexpr double OWN_SHARE = 1.0 / (HISTORY_FRAMES + 1.0);
    const auto brighter = [&](const Shader& shader, Weights* found) {
      Pass temporal;
      if (!make_pass(shader, &temporal) || !load_history(kept)) return false;
      std::swap(passes[1], temporal);
      std::vector<RTXDI_PackedDIReservoir> initial;
      std::vector<RTXDI_PackedDIReservoir> shaded;
      std::vector<uint8_t> slm;
      std::vector<uint8_t> skin;
      const bool ran = run(false, FRAMES + 9, DI_HISTORY | DI_NO_SPATIAL, &initial, &shaded, &slm, &skin);
      std::swap(passes[1], temporal);
      *found = {};
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const double weight = shaded[place(x, y)].weight;
          const bool second = std::abs(weight - OWN_PICK) <= 2e-2;
          found->wrong += (second || std::abs(weight - HISTORY_PICK) <= 2e-3) ? 0 : 1;
          found->second += second ? 1.0 / PIXELS : 0.0;
          found->mean += weight / PIXELS;
        }
      }
      return ran;
    };
    Weights last;
    Weights this_trace;
    CHECK(brighter(shipped[1], &last));
    CHECK(brighter(with_mutant(shipped[1], BRIDGE, "Luminance(DiLight(surface.texel, surface.position, DiLightOf(light_sample.light, light_sample.last), light_sample.position))",
                                        "Luminance(DiLight(surface.texel, surface.position, DiLightOf(light_sample.last ? OtherListed(light_sample.light, false) : light_sample.light, false), light_sample.position))"), &this_trace));
    const double error = 4.0 * std::sqrt(OWN_SHARE * (1.0 - OWN_SHARE) / PIXELS);
    const bool part19 = misread == 0 && misread_mutant > 0 && last.wrong == 0 && std::abs(last.second - OWN_SHARE) <= error && std::abs(last.mean - 1.0) <= 2e-4 + error
                        && this_trace.wrong > 0;
    std::printf("%s 19 the last trace's lights: %u of 256 reads wrong (mutant %u); a light twice as bright: W not %.4f or %.4f at %u pixels, the second at "
                "%.5f of them (%.5f within 4 standard errors), mean %.5f; mutant (this trace's colour) %u wrong, mean %.5f (each must be > 0)\n",
                part19 ? "PASS" : "FAIL", misread, misread_mutant, HISTORY_PICK, OWN_PICK, last.wrong, last.second, OWN_SHARE, last.mean, this_trace.wrong, this_trace.mean);
    failures += part19 ? 0 : 1;
  }

  // 20. The pages' own table, then the passes at each turn of three over a last trace's page of light 0's picks (its uv marked, M 20,
  // W 1) beside pages of light 3's (not listed, W 1000).
  {
    using twattila::dlaa_helper::DiPages;
    // The initial, temporal and spatial passes hand their samples on in one page, the shading reads the spatial pass's.
    const auto roles = [](const RTXDI_DIBufferIndices& indices) {
      return indices.initialSamplingOutputBufferIndex == indices.temporalResamplingOutputBufferIndex && indices.temporalResamplingOutputBufferIndex == indices.spatialResamplingInputBufferIndex
             && indices.spatialResamplingOutputBufferIndex == indices.shadingInputBufferIndex && indices.temporalResamplingInputBufferIndex != indices.initialSamplingOutputBufferIndex;
    };
    rtxdi::ReSTIRDIContext context({.NeighborOffsetCount = OFFSETS, .RenderWidth = WIDTH, .RenderHeight = HEIGHT});
    context.SetResamplingMode(rtxdi::ReSTIRDI_ResamplingMode::TemporalAndSpatial);
    uint32_t roles_wrong = 0;
    uint32_t handed_on = 0;
    for (uint32_t frame = 0; frame < 7; ++frame) {
      context.SetFrameIndex(frame);
      const RTXDI_DIBufferIndices indices = context.GetBufferIndices();
      roles_wrong += (roles(indices) && (frame == 0 || indices.temporalResamplingInputBufferIndex == handed_on)) ? 0 : 1;
      handed_on = indices.shadingInputBufferIndex;
    }
    // [NV: RTX Remix a437ee8 rtxdi_reservoir_pages.slangh:35-73] by the traces that ran; every third trace of `skipped` does not.
    const auto table = [&](bool kept) {
      uint32_t wrong = 0;
      for (const uint32_t held : {2u, 3u}) {
        for (const bool skipped : {false, true}) {
          DiPages pages = {.held = held};
          uint32_t shaded_last = 0;
          uint32_t runs = 0;
          for (uint32_t trace = 0; trace < 12; ++trace) {
            const RTXDI_DIBufferIndices indices = pages.Indices();
            if (skipped && trace % 3 == 2) continue;
            const uint32_t scratch = (held == 3) ? 2 : 1;
            const uint32_t history = (held == 3) ? (runs & 1) : 0;
            const uint32_t output = (held == 3) ? (~runs & 1) : 0;
            wrong += (roles(indices) && indices.temporalResamplingOutputBufferIndex == scratch && indices.temporalResamplingInputBufferIndex == history
                      && indices.shadingInputBufferIndex == output && indices.temporalResamplingInputBufferIndex == shaded_last)
                         ? 0
                         : 1;
            shaded_last = indices.shadingInputBufferIndex;
            if (kept) pages.last_output = shaded_last;
            ++runs;
          }
        }
      }
      return wrong;
    };
    const uint32_t pages_wrong = table(true);
    const uint32_t unkept_wrong = table(false);
    // The third page: asked for with the gradient alone.
    const bool need = DiPages::Asked(false) == 2 && DiPages::Asked(true) == 3;
    // The host's lines: the block's pages, the last output kept with the history's frame and with a play's snapshot, the memory made again for
    // another count once the card is past the last list (no play can show that: a play waits for each request), without a history and without
    // the old buffer's view; no gradient without three pages; RTXDI's part whole given back to NEE-AT; a barrier behind each pass. Only
    // DropDi and EnsureDi let go of the reservoirs: gone by themselves elsewhere, NEE-AT's line would never give the rest back.
    const std::string host = text_of(helper + "rt_d3d12.hpp");
    const std::array<std::string, 11> lines = {
        "const RTXDI_DIBufferIndices di_arrays = di_pages_.Indices();",
        ".arrays = di_arrays,",
        ".output_page = di_arrays.shadingInputBufferIndex,",
        "        di_frame_ = decided.frame;\n        di_answers_kept_ = decided.answers_kept;\n        di_pages_.last_output = decided.output_page;\n",
        "    di_pages_ = objects.di_pages;\n",
        "      bytes += (di_pages_.held == pages ? 0u : uint64_t{layout.reservoirArrayPitch} * pages * DI_RESERVOIR_BYTES)",
        "NEE-AT's).\n    if (!WaitFor(own_value_)) return false;\n#if defined(RENODX_UNIFIED_PT_MODULE)",
        "    if (rtxdi && di_pages_.held != pages) {\n      di_reservoirs_.Reset();\n      di_pages_ = {};\n      di_frame_ = UINT32_MAX;\n"
        "      device_->CreateUnorderedAccessView(nullptr, nullptr, &DI_RESERVOIRS_NULL, Descriptor(DI_RESERVOIRS));\n    }\n",
        "&& pair_.cleaned_frame + 1 == decided.frame && decided.change_for_denoiser && arm != L'0'\n                                  && di_pages_.held == 3;",
        "    if (di_reservoirs_ && neeat_frame_ != UINT32_MAX && neeat_frame_ + 1 == frame && (di_frame_ == UINT32_MAX || di_frame_ + unused_frames < frame)\n"
        "        && WaitFor(own_value_)) {\n      give_back_torches();\n",
        "          list->SetPipelineState(di_passes[pass]);\n          list->Dispatch((decided.size[0] + 7) / 8, (decided.size[1] + 7) / 8, 1);\n          list->ResourceBarrier(1, &uav_barrier);\n"};
    const auto missing_in = [&](const std::string& text, bool tell) {
      size_t missing = 0;
      for (const std::string& line : lines) {
        if (text.find(line) != std::string::npos) continue;
        ++missing;
        if (tell) std::printf("20: not in rt_d3d12.hpp: %s\n", line.c_str());
      }
      // The pages go behind the wait (lines[6], lines[7]).
      if (text.find(lines[6]) > text.find(lines[7])) {
        ++missing;
        if (tell) std::printf("20: EnsureDi lets go of the pages before it has waited\n");
      }
      constexpr std::string_view LET_GO = " di_reservoirs_.Reset();";
      size_t let_go = 0;
      for (size_t at = text.find(LET_GO); at != std::string::npos; at = text.find(LET_GO, at + 1)) {
        ++let_go;
      }
      if (let_go != 2) {
        ++missing;
        if (tell) std::printf("20: rt_d3d12.hpp lets go of the reservoirs in %zu places, not in DropDi and EnsureDi alone\n", let_go);
      }
      return missing;
    };
    const size_t lines_missing = missing_in(host, true);
    const std::array<std::pair<std::string, std::string>, 7> faults = {{
        {"if (rtxdi && di_pages_.held != pages) {", "if (rtxdi && di_pages_.held < pages) {"},
        {"(di_pages_.held == pages ? 0u", "(di_pages_.held >= pages ? 0u"},
        {"NEE-AT's).\n    if (!WaitFor(own_value_)) return false;\n", "NEE-AT's).\n"},
        {"      di_frame_ = UINT32_MAX;\n      device_->CreateUnorderedAccessView(nullptr, nullptr, &DI_RESERVOIRS_NULL, Descriptor(DI_RESERVOIRS));\n    }\n",
         "      di_frame_ = UINT32_MAX;\n    }\n"},
        {"\n                                  && di_pages_.held == 3;", ";"},
        {"if (di_reservoirs_ && neeat_frame_ != UINT32_MAX", "if (di_offsets_ && neeat_frame_ != UINT32_MAX"},
        {"    // Its sun rays' starts: the last trace with the sun in the memory.\n", "    di_reservoirs_.Reset();\n"}}};
    // By hand, for every line still stands: the pages let go of above the wait.
    std::string early = host;
    if (const size_t at = early.find(lines[7]); at != std::string::npos) {
      early.erase(at, lines[7].size());
      const size_t wait = early.find("    // Before anything is made: a failure drops the members too");
      early.insert(std::min(wait, early.size()), lines[7]);
    }
    const bool early_seen = missing_in(early, false) == 1;
    size_t faults_seen = 0;
    for (const auto& [from, to] : faults) {
      const size_t at = host.find(from);
      if (at == std::string::npos) {
        std::printf("20: nowhere to plant: %s\n", from.c_str());
        continue;
      }
      std::string planted = host;
      faults_seen += (missing_in(planted.replace(at, from.size(), to), false) > 0) ? 1 : 0;
    }
    place_far_lights();
    keep_lights();
    // The last trace's array changed, and pixels without its marked pick after the passes.
    const auto turn = [&](const std::array<Shader, 4>& shaders, uint32_t* changed, uint32_t* not_carried) {
      std::array<Pass, 4> turned;
      for (size_t pass = 0; pass < turned.size(); ++pass) {
        if (!make_pass(shaders[pass], &turned[pass])) return false;
      }
      std::swap(passes, turned);
      *changed = 0;
      *not_carried = 0;
      bool ran = true;
      for (last_array = 0; last_array < 2 && ran; ++last_array) {
        std::vector<RTXDI_PackedDIReservoir> history(size_t{layout.reservoirArrayPitch} * ARRAYS,
                                                     {.lightData = LIGHT_VALID | 3u, .mVisibility = 20u << 18, .targetPdf = 1.f, .weight = 1000.f});
        const RTXDI_PackedDIReservoir marked = {.lightData = LIGHT_VALID, .uvData = HISTORY_UV, .mVisibility = 20u << 18, .targetPdf = 1.f, .weight = 1.f};
        std::fill_n(history.begin() + (size_t{last_array} * layout.reservoirArrayPitch), layout.reservoirArrayPitch, marked);
        std::vector<RTXDI_PackedDIReservoir> initial;
        std::vector<RTXDI_PackedDIReservoir> shaded;
        std::vector<uint8_t> slm;
        std::vector<uint8_t> skin;
        ran = load_history(history) && run(false, FRAMES + 10 + last_array, DI_HISTORY | DI_NO_SPATIAL, &initial, &shaded, &slm, &skin);
        if (!ran) break;
        const std::vector<uint8_t> after = read_buffer(reservoirs.Get(), last_array * array_bytes, array_bytes);
        for (size_t at = 0; at < layout.reservoirArrayPitch; ++at) {
          *changed += (std::memcmp(after.data() + (at * sizeof(marked)), &marked, sizeof(marked)) == 0) ? 0 : 1;
        }
        for (uint32_t y = 0; y < HEIGHT; ++y) {
          for (uint32_t x = 0; x < WIDTH; ++x) {
            const RTXDI_PackedDIReservoir& output = shaded[place(x, y)];
            const bool right = output.lightData == LIGHT_VALID && std::abs(output.weight - 1.f) <= 2e-3f;
            *not_carried += right ? 0 : 1;
          }
        }
      }
      last_array = 0;
      std::swap(passes, turned);
      return ran;
    };
    std::array<Shader, 4> over_history = shipped;
    for (Shader& shader : over_history) {
      shader.mutant = {SURFACE, "#define DI_SHADE_ARRAY di_settings.bufferIndices.shadingInputBufferIndex", "#define DI_SHADE_ARRAY di_settings.bufferIndices.temporalResamplingInputBufferIndex"};
    }
    uint32_t changed = 0;
    uint32_t not_carried = 0;
    uint32_t changed_mutant = 0;
    uint32_t not_carried_mutant = 0;
    CHECK(turn(shipped, &changed, &not_carried));
    CHECK(turn(over_history, &changed_mutant, &not_carried_mutant));
    const bool part20 = roles_wrong == 0 && pages_wrong == 0 && unkept_wrong > 0 && need && lines_missing == 0 && faults_seen == faults.size() && early_seen && changed == 0 && not_carried == 0 && changed_mutant > 0;
    std::printf("%s 20 the reservoirs' pages: %u of 7 frames of RTXDI's own context in other roles; %u of 40 traces unlike RTX Remix's table (CONTROL without "
                "the last output kept %u, must be > 0); the third page by need %d; %zu of the host's lines missing (CONTROL: %zu of %zu planted faults seen); over both turns %u of the last trace's "
                "reservoirs changed, %u pixels without their light at W 1; mutant (the shading over the history) %u changed (must be > 0)\n",
                part20 ? "PASS" : "FAIL", roles_wrong, pages_wrong, unkept_wrong, need ? 1 : 0, lines_missing, faults_seen, faults.size(), changed, not_carried, changed_mutant);
    failures += part20 ? 0 : 1;
    fill(last_positions_texture.Get(), last_positions.data(), 16);
    CHECK(execute());
  }

  // 21. The ray queries of each pass's DXIL that do not cull what is not opaque (RAY_FLAG_CULL_NON_OPAQUE).
  {
    const auto exact_queries = [](const std::string& disassembly) {
      constexpr std::string_view QUERY = "@dx.op.allocateRayQuery(i32 178, i32 ";
      uint32_t exact = 0;
      for (size_t at = disassembly.find(QUERY); at != std::string::npos; at = disassembly.find(QUERY, at + 1)) {
        exact += (std::strtoul(disassembly.c_str() + at + QUERY.size(), nullptr, 10) & D3D12_RAY_FLAG_CULL_NON_OPAQUE) != 0 ? 0 : 1;
      }
      return exact;
    };
    Shader without = shipped[0];
    std::erase(without.defines, L"DI_CONSERVATIVE");
    Pass exact_initial;
    CHECK(make_pass(without, &exact_initial));
    const std::array<uint32_t, 5> exact = {exact_queries(passes[0].disassembly), exact_queries(passes[1].disassembly), exact_queries(passes[2].disassembly),
                                           exact_queries(passes[3].disassembly), exact_queries(exact_initial.disassembly)};
    const bool part21 = exact[0] == 0 && exact[1] == 0 && exact[2] == 0 && exact[3] > 0 && exact[4] > 0;
    std::printf("%s 21 the conservative rays: queries that see leaves: initial %u, temporal %u, spatial %u (0 each), shading %u (> 0); mutant (the initial pass without "
                "DI_CONSERVATIVE) %u (must be > 0)\n",
                part21 ? "PASS" : "FAIL", exact[0], exact[1], exact[2], exact[3], exact[4]);
    failures += part21 ? 0 : 1;
  }

  // 22. Every ReGIR call of the helper's shaders that takes the light tiles' segment.
  {
    const auto calls = [](const std::string& text, uint32_t* found) {
      uint32_t without_tiles = 0;
      for (const std::string_view call : {"RTXDI_InitializeLocalLightSelectionContextReGIRRIS(", "RTXDI_PresampleLocalLightsForReGIR("}) {
        for (size_t at = text.find(call); at != std::string::npos; at = text.find(call, at + 1)) {
          ++*found;
          without_tiles += std::string_view(text).substr(at, text.find(';', at) - at).find("RegirLightTiles()") == std::string_view::npos ? 1 : 0;
        }
      }
      return without_tiles;
    };
    const auto empty_segments = [](const std::string& text) {
      constexpr std::string_view EMPTY = "(RTXDI_RISBufferSegmentParameters)0";
      uint32_t count = 0;
      for (size_t at = text.find(EMPTY); at != std::string::npos; at = text.find(EMPTY, at + 1)) {
        // RegirLightTiles' own: the first statement of its body.
        const size_t tiles = text.rfind("RTXDI_RISBufferSegmentParameters RegirLightTiles() {", at);
        count += tiles == std::string::npos || text.find(';', tiles) < at ? 1 : 0;
      }
      return count;
    };
    uint32_t found = 0;
    uint32_t without_tiles = 0;
    uint32_t empty = 0;
    std::string where;
    for (const auto& entry : std::filesystem::directory_iterator(helper)) {
      if (!entry.path().extension().string().starts_with(".hlsl")) continue;
      const std::string text = text_of(entry.path().string());
      const uint32_t here = calls(text, &found);
      const uint32_t empty_here = empty_segments(text);
      without_tiles += here;
      empty += empty_here;
      if (here + empty_here != 0) where += " " + entry.path().filename().string();
    }
    std::string emptied = text_of(helper + "rt_rtxdi_pt_bridge.hlsli");
    const size_t tiles = emptied.find("RegirLightTiles()");
    CHECK(tiles != std::string::npos);
    emptied.replace(tiles, std::string_view("RegirLightTiles()").size(), "(RTXDI_RISBufferSegmentParameters)0");
    uint32_t ignored = 0;
    const uint32_t mutant = calls(emptied, &ignored);
    const uint32_t mutant_empty = empty_segments(emptied);
    const bool part22 = found >= 3 && without_tiles == 0 && empty == 0 && mutant > 0 && mutant_empty > 0;
    std::printf("%s 22 the picks' power tiles: %u of %u ReGIR calls without RegirLightTiles(), %u empty segments elsewhere%s (must be 0 of at least 3, 0); "
                "mutant (the ReSTIR PT bridge's empty) %u, %u (each must be > 0)\n",
                part22 ? "PASS" : "FAIL", without_tiles, found, empty, where.c_str(), mutant, mutant_empty);
    failures += part22 ? 0 : 1;
  }

  // 17, after the parts above: it changes the scene and the lights. 129600 surfaces within 90 m of the cells' centre, at any height to 3 m
  // and facing anywhere, among 60 walls.
  {
    constexpr uint32_t SURFACES = 129600;
    constexpr uint32_t BLOCKS = 16;
    constexpr uint32_t BLOCK_FRAMES = 64;
    constexpr float EXTENT = 90.f;
    std::mt19937 scene_random(2379);
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    const auto within = [&](float low, float high) { return low + ((high - low) * unit(scene_random)); };
    for (uint32_t wall = 0; wall < 60; ++wall) {
      const float x = within(-EXTENT, EXTENT);
      const float z = within(-EXTENT, EXTENT);
      const float angle = within(0.f, 6.2831853f);
      const float along = within(2.f, 8.f);
      const float height = within(1.f, 5.f);
      const std::array<std::array<float, 3>, 4> corners = {{{x, 0.f, z}, {x + (along * std::cos(angle)), 0.f, z + (along * std::sin(angle))},
                                                            {x + (along * std::cos(angle)), height, z + (along * std::sin(angle))}, {x, height, z}}};
      for (const size_t corner : {0, 1, 2, 0, 2, 3}) triangles.push_back(corners[corner]);
    }
    Scene walls;
    CHECK(make_scene(triangles, &walls));
    scene_tlas = walls.tlas.Get();
    for (size_t light = 0; light < lights.size(); ++light) {
      lights[light] = {within(-85.f, 85.f), within(1.f, 5.f), within(-85.f, 85.f), within(8.f, 25.f)};
      colours[light] = {within(0.2f, 3.f), within(0.2f, 3.f), within(0.2f, 3.f), 1.f};
      kinds[light >> 2] = (kinds[light >> 2] & ~(0xFFu << ((light & 3) * 8))) | ((scene_random() & 1u) << ((light & 3) * 8));
    }
    std::vector<Float4> surfaces;
    for (uint32_t index = 0; index < SURFACES; ++index) {
      const float up = within(-0.3f, 1.f);
      const float angle = within(0.f, 6.2831853f);
      const float side = std::sqrt(std::max(1.f - (up * up), 0.f));
      surfaces.push_back({within(-EXTENT, EXTENT), within(0.01f, 3.f), within(-EXTENT, EXTENT), 0.f});
      surfaces.push_back({side * std::cos(angle), up, side * std::sin(angle), 0.f});
    }
    const ComPtr<ID3D12Resource> input = default_buffer(surfaces.data(), surfaces.size() * sizeof(Float4));
    struct Torch {
      double mean = 0.0;    // the frames' light over the exact sum
      double error = 0.0;     // its standard error, by the blocks
      double noise_50 = 0.0;  // a frame's deviation over the exact light, by surface: the middle one and the 75th in 100
      double noise_75 = 0.0;
      size_t lit = 0;
      size_t sky_part = 0;  // bytes of the sky's part that the torches' passes changed
    };
    struct Cells {
      float size;
      float centre;  // their centre's height
      uint32_t lights;
      uint32_t samples = 8;  // a slot's candidates (REGIR_BUILD_SAMPLES)
      uint32_t parts = 2;    // of the buffer before the cells: the powers' tiles, the sky's as many (rt_rtxdi_bridge.hlsli SkyTiles)
    };
    // The whole list past b4's 128: torches as theirs.
    std::vector<ListedTorch> many(9576);
    for (ListedTorch& torch : many) {
      torch = {.place = {within(-85.f, 85.f), within(1.f, 5.f), within(-85.f, 85.f)}, .reach = within(8.f, 25.f),
               .colour = {within(0.2f, 3.f), within(0.2f, 3.f), within(0.2f, 3.f)}, .kind = scene_random() & 1u};
    }
    // rt_d3d12.hpp's onion (its defaults, REGIR_LIGHTS_PER_CELL, REGIR_BUILD_SAMPLES, REGIR_SAMPLING_JITTER) and its slots.
    const auto onion = [&](const Cells& scene, bool by_power, uint32_t* slots) {
      constexpr uint32_t LIGHTS_PER_CELL = 512;
      rtxdi::RISBufferSegmentAllocator segments;
      for (uint32_t part = 0; by_power && part < scene.parts; ++part) segments.AllocateSegment(TILE_PICKS);
      const rtxdi::ReGIRContext context({.mode = rtxdi::ReGIRMode::Onion, .lightsPerCell = LIGHTS_PER_CELL}, segments);
      const rtxdi::ReGIROnionCalculatedParameters calculated = context.GetReGIROnionCalculatedParameters();
      ReGIR_Parameters regir = {.commonParams = {.localLightSamplingFallbackMode = static_cast<uint32_t>(by_power ? REGIR_LOCAL_LIGHT_FALLBACK_MODE_POWER_RIS
                                                                                                                   : REGIR_LOCAL_LIGHT_FALLBACK_MODE_UNIFORM),
                                                 .centerY = scene.centre,
                                                 .risBufferOffset = context.GetReGIRCellOffset(),
                                                 .lightsPerCell = LIGHTS_PER_CELL,
                                                 .cellSize = scene.size,
                                                 .samplingJitter = 2.f,
                                                 .localLightPresamplingMode = static_cast<uint32_t>(by_power ? REGIR_LOCAL_LIGHT_PRESAMPLING_MODE_POWER_RIS
                                                                                                              : REGIR_LOCAL_LIGHT_PRESAMPLING_MODE_UNIFORM),
                                                 .numRegirBuildSamples = scene.samples}};
      for (size_t index = 0; index < calculated.regirOnionLayers.size(); ++index) {
        regir.onionParams.layers[index] = calculated.regirOnionLayers[index];
        regir.onionParams.layers[index].innerRadius *= scene.size;
        regir.onionParams.layers[index].outerRadius *= scene.size;
      }
      std::ranges::copy(calculated.regirOnionRings, regir.onionParams.rings);
      regir.onionParams.numLayerGroups = static_cast<uint32_t>(calculated.regirOnionLayers.size());
      regir.onionParams.cubicRootFactor = calculated.regirOnionCubicRootFactor;
      regir.onionParams.linearFactor = calculated.regirOnionLinearFactor;
      *slots = context.GetReGIRLightSlotCount();
      return regir;
    };
    // `root` another repository (before R-2379: uniform candidates, no powers); empty: this one.
    const auto torch = [&](const std::string& root, const Shader& powers_build, const std::array<std::string, 2>& change, const Cells& scene, Torch* found, const std::vector<std::wstring>& more = {}) {
      const bool by_power = root.empty();
      Shader build = {.file = L"rt_regir_presample.hlsl", .defines = {}, .repository = root};
      Shader paths = {.file = L"..\\..\\..\\..\\test\\tw_rt_di\\di_probe.hlsl",
                      .defines = {L"PROBE_TORCH", L"BLOCK_FRAMES=" + std::to_wstring(BLOCK_FRAMES)}, .repository = root};
      if (by_power) paths.defines.emplace_back(L"PROBE_LIST");
      paths.defines.insert(paths.defines.end(), more.begin(), more.end());
      if (!change[0].empty()) build.mutant = {BRIDGE, change[0], change[1]};
      Pass cells_pass;
      Pass torch_pass;
      std::array<Pass, 4> powers_passes;
      if (!make_pass(build, &cells_pass) || !make_pass(paths, &torch_pass)) return false;
      if (by_power) {
        const std::array<const Shader*, 4> builds = {&powers_build, &large_mips_shader, &small_mips_shader, &tiles_shader};
        for (size_t step = 0; step < builds.size(); ++step) {
          if (!make_pass(*builds[step], &powers_passes[step])) return false;
        }
      }
      uint32_t slots = 0;
      const ReGIR_Parameters regir = onion(scene, by_power, &slots);
      const uint32_t elements = regir.commonParams.risBufferOffset + slots;
      constexpr uint8_t UNTOUCHED = 0xA5;
      const std::vector<uint8_t> untouched(size_t{elements} * 8, UNTOUCHED);
      const ComPtr<ID3D12Resource> cells = default_buffer(untouched.data(), untouched.size());
      const std::vector<Float4> zeros(size_t{SURFACES} * BLOCKS);
      const ComPtr<ID3D12Resource> output = default_buffer(zeros.data(), zeros.size() * sizeof(Float4));
      const std::map<std::string, Bound> bound = bind_powers({
          {"sun", {sun_texture.Get()}},
          {"regir_cells", {cells.Get(), DXGI_FORMAT_R32G32_UINT, elements}},
          {"probe_in", {input.Get(), DXGI_FORMAT_UNKNOWN, SURFACES * 2, sizeof(Float4)}},
          {"probe_out", {output.Get(), DXGI_FORMAT_UNKNOWN, SURFACES * BLOCKS, sizeof(Float4)}},
      });
      light_total = std::min(scene.lights, 128u);
      if (scene.lights > 128) {
        whole.assign(many.begin(), many.begin() + scene.lights);
        write_list(whole, {});
      }
      std::vector<Pass*> steps = {&cells_pass, &torch_pass};
      if (by_power) {
        for (Pass& pass : powers_passes) steps.push_back(&pass);
      }
      for (Pass* pass : steps) bind_pass(pass, bound);
      for (uint32_t frame = 1; frame <= BLOCKS * BLOCK_FRAMES; ++frame) {
        for (Pass* pass : steps) {
          set_constants(pass, frame, 0, RECONSTRUCTED);
          set_bytes(pass, "Lights", "regir", &regir, sizeof(regir));
          set_uint(pass, "Paths", "lights_in_bounce", 128u | 512u);  // LIGHTS_IN_PATHS, LIGHTS_REGIR
        }
        for (size_t step = 0; by_power && step < powers_passes.size(); ++step) {
          if (!dispatch(&powers_passes[step], POWER_GROUPS[step][0], POWER_GROUPS[step][1])) return false;
        }
        if (!dispatch(&cells_pass, (slots + 63) / 64, 1) || !dispatch(&torch_pass, (SURFACES + 63) / 64, 1)) return false;
      }
      light_total = LIGHTS;
      whole.clear();
      const std::vector<uint8_t> bytes = read_buffer(output.Get(), 0, zeros.size() * sizeof(Float4));
      std::vector<Float4> sums(zeros.size());
      std::memcpy(sums.data(), bytes.data(), bytes.size());
      if (by_power) {
        found->sky_part = std::ranges::count_if(read_buffer(cells.Get(), size_t{TILE_PICKS} * 8, size_t{TILE_PICKS} * 8), [](uint8_t byte) { return byte != UNTOUCHED; });
      }
      double exact = 0.0;
      std::array<double, BLOCKS> blocks = {};
      std::vector<double> noise;
      for (uint32_t index = 0; index < SURFACES; ++index) {
        double sum = 0.0;
        double squares = 0.0;
        for (uint32_t block = 0; block < BLOCKS; ++block) {
          const Float4& part = sums[(size_t{block} * SURFACES) + index];
          blocks[block] += part[0] / double{BLOCK_FRAMES};
          sum += part[0];
          squares += part[1];
        }
        const double light = sums[index][2];
        exact += light;
        constexpr double RUN = double{BLOCKS} * BLOCK_FRAMES;
        if (light > 0.0) noise.push_back(std::sqrt(std::max((squares / RUN) - ((sum / RUN) * (sum / RUN)), 0.0)) / light);
      }
      double deviation = 0.0;
      for (double& block : blocks) {
        block /= exact;
        found->mean += block / BLOCKS;
      }
      for (const double block : blocks) deviation += (block - found->mean) * (block - found->mean) / (BLOCKS - 1);
      found->error = std::sqrt(deviation / BLOCKS);
      std::ranges::sort(noise);
      found->lit = noise.size();
      if (noise.empty()) return tw_test::TranslatesAhead();  // no pass has run there: no light
      found->noise_50 = noise[noise.size() / 2];
      found->noise_75 = noise[noise.size() * 3 / 4];
      return true;
    };
    bool part17 = true;
    for (const Cells& scene : {Cells{0.5f, 1.7f, 29}, Cells{0.5f, 1.7f, 128}, Cells{0.5f, 40.f, 128}, Cells{0.5f, 1.7f, 1000}, Cells{0.5f, 1.7f, 9576}}) {
      Torch now;
      CHECK(torch({}, powers_shader, {}, scene, &now));
      const bool passed = std::abs(now.mean - 1.0) <= 3.0 * now.error && 3.0 * now.error <= 0.005 && now.sky_part == 0;
      part17 = part17 && passed;
      std::string beside;
      if (argc > 4 && scene.lights <= 128) {
        Torch other;
        CHECK(torch(argv[4], powers_shader, {}, {.size = 2.f, .centre = scene.centre, .lights = scene.lights}, &other));
        beside = std::format("; the other repository's (2 m, uniform) {:.5f} (standard error {:.5f}), noise {:.3f} / {:.3f}", other.mean, other.error, other.noise_50,
                             other.noise_75);
      }
      std::printf("%s 17 the paths' torch light, %u lights, cells of %g m (%u samples a slot), their centre %g m up: %.5f of the exact sum (standard error %.5f, %.1f of them off), noise %.3f / %.3f "
                  "(median / p75 of %zu lit surfaces), %zu bytes of the sky's part changed%s\n",
                  passed ? "PASS" : "FAIL", scene.lights, scene.size, scene.samples, scene.centre, now.mean, now.error, std::abs(now.mean - 1.0) / now.error,
                  now.noise_50, now.noise_75, now.lit, now.sky_part, beside.c_str());
    }
    {
      Torch left_out;
      CHECK(torch({}, powers_shader, {REACH_TEST, "if (light_distance >= reach) return 0.f;"}, {0.5f, 40.f, 128}, &left_out));
      const bool caught = left_out.mean < 1.0 - (3.0 * left_out.error);
      part17 = part17 && caught;
      std::printf("%s 17 mutant (only the lights that reach the volume's centre alone): %.5f (standard error %.5f; must be under 1 by over 3)\n", caught ? "PASS" : "FAIL",
                  left_out.mean, left_out.error);
    }
    {
      Torch over_it;
      CHECK(torch({}, powers_shader, {}, {.size = 0.5f, .centre = 1.7f, .lights = 29, .parts = 1}, &over_it));
      part17 = part17 && over_it.sky_part != 0;
      std::printf("%s 17 mutant (one part alone before the cells): %zu bytes of the sky's part changed (must be more than 0)\n", over_it.sky_part != 0 ? "PASS" : "FAIL", over_it.sky_part);
    }
    // The same pick at a cloth (di_probe.hlsl PROBE_LEAF): its side, its share, its ray's start. Without the walls the faults give 0.83,
    // 1.44 and 1.17 of the sum.
    for (const std::wstring fault : {L"", L"MUTANT_LEAF_BACK_DARK", L"MUTANT_LEAF_WHOLE_FRONT", L"MUTANT_LEAF_TORCH_START"}) {
      std::vector<std::wstring> more = {L"PROBE_LEAF"};
      if (!fault.empty()) more.push_back(fault);
      Torch cloth;
      CHECK(torch({}, powers_shader, {}, {0.5f, 1.7f, 128}, &cloth, more));
      const bool passed = fault.empty() ? (std::abs(cloth.mean - 1.0) <= 3.0 * cloth.error && 3.0 * cloth.error <= 0.005) : (std::abs(cloth.mean - 1.0) > 0.05);
      part17 = part17 && passed;
      std::printf("%s 17 at a cloth%s%ls: %.5f of the exact sum (standard error %.5f)%s\n", passed ? "PASS" : "FAIL", fault.empty() ? "" : ", fault ", fault.c_str(), cloth.mean,
                  cloth.error, fault.empty() ? "" : "; must be off by over 0.05");
    }
    failures += part17 ? 0 : 1;

    // 26. The floor's pixels 4.5 cm apart, the camera 60 m over its middle, the cells' centre 1.7 m up there.
    {
      constexpr float WIDE = 0.045f;
      constexpr uint32_t STEP = 16;  // of the pixels measured, each way
      constexpr uint32_t MEASURED = (WIDTH / STEP) * (HEIGHT / STEP);
      constexpr uint32_t SETTLE = 32;
      constexpr uint32_t CHAIN_FRAMES = 32;  // a block's
      constexpr uint32_t LIGHTS_ALL = 32768;
      constexpr uint32_t DI_NO_BOIL = 128;
      constexpr float WIDE_CONE = 0.02f;
      constexpr std::array<Float4, 4> WIDE_CAMERA = {{{60.f / (WIDE * WIDTH / 2), 0.f, 0.f, 0.f}, {0.f, 0.f, -60.f / (WIDE * HEIGHT / 2), 0.f}, {0.f, -1.f, 0.f, 59.5f}, {0.f, -1.f, 0.f, 60.f}}};
      std::vector<Float4> wide(size_t{WIDTH} * HEIGHT);
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const float at[2] = {(static_cast<float>(x) + 0.5f - (WIDTH / 2)) * WIDE, (static_cast<float>(y) + 0.5f - (HEIGHT / 2)) * WIDE};
          wide[(size_t{y} * WIDTH) + x] = {at[0], 0.f, at[1], std::hypot(at[0], 60.f, at[1])};
        }
      }
      sun[1] = {0.f, 60.f, 0.f, 1.f};
      fill(sun_texture.Get(), sun.data(), 16);
      fill(positions_texture.Get(), wide.data(), 16);
      fill(last_positions_texture.Get(), wide.data(), 16);
      for (auto& tile_list : tile_lists) {
        tile_list.resize(29);
        std::iota(tile_list.begin(), tile_list.end(), 0u);
      }
      std::vector<uint32_t> mask;
      std::vector<std::array<uint32_t, 4>> members;
      mask_and_members(false, &mask, &members);
      fill(mask_texture.Get(), mask.data(), 4);
      fill(members_texture.Get(), members.data(), 16);
      CHECK(execute());
      light_size = 0.f;
      enum class List { HELD, SHUFFLED, SHUFFLED_ONE_MAP, SHUFFLED_NO_MAPS };
      struct Arm {
        Cells cells;
        bool whole_list = true;  // LIGHTS_ALL; else the tiles' lists
        bool sun = false;        // the sun in the memory too, NVIDIA's set with the cells
        List order = List::HELD;
        uint32_t first_half = 0;
        twattila::dlaa_helper::TorchQuality quality = twattila::dlaa_helper::TorchQuality::OWN;
        uint32_t block_frames = CHAIN_FRAMES;
      };
      struct Chain {
        double mean = 0.0;   // the frames' light over the exact sum
        double error = 0.0;
        double history = 0.0;  // the shaded reservoirs' mean M
        double history_error = 0.0;
        double noise = 0.0;  // a frame's deviation over the exact light, the middle pixel's
        double exact = 0.0;
        std::vector<Float4> sums;
      };
      const auto chain = [&](const Shader& powers_build, const Arm& arm, Chain* found, const Shader& first_build) {
        const Shader cells_build = {.file = L"rt_regir_presample.hlsl", .defines = {}};
        Shader measure_build = {.file = L"..\\..\\..\\..\\test\\tw_rt_di\\di_probe.hlsl",
                                      .defines = {L"PATH_DI", L"PROBE_FIRST_SURFACES", L"BLOCK_FRAMES=" + std::to_wstring(arm.block_frames),
                                                  L"FIRST_FRAME=" + std::to_wstring(SETTLE + 1), L"STEP=" + std::to_wstring(STEP)}};
        if (arm.sun) measure_build.defines.emplace_back(L"PROBE_WITH_SUN");
        constexpr size_t MEASURE = 8;
        std::vector<const Shader*> builds = {&powers_build, &large_mips_shader, &small_mips_shader, &tiles_shader, &cells_build,
                                             &first_build,  &shipped[1],        &shipped[2],        &measure_build};
        // The shading, where the next frame reads what it stores.
        if (TorchPreset(arm.quality, arm.whole_list).reuse_final_ray) builds.push_back(&shipped[3]);
        std::vector<Pass> steps(builds.size());
        uint32_t slots = 0;
        const ReGIR_Parameters regir = onion(arm.cells, true, &slots);
        const uint32_t elements = regir.commonParams.risBufferOffset + slots;
        const ComPtr<ID3D12Resource> cells = default_buffer(nullptr, size_t{elements} * 8);
        const std::vector<Float4> zeros(size_t{MEASURED} * BLOCKS);
        const ComPtr<ID3D12Resource> output = default_buffer(zeros.data(), zeros.size() * sizeof(Float4));
        std::map<std::string, Bound> bound = bind_powers(di_bound());
        bound["regir_cells"] = {cells.Get(), DXGI_FORMAT_R32G32_UINT, elements};
        bound["probe_out"] = {output.Get(), DXGI_FORMAT_UNKNOWN, MEASURED * BLOCKS, sizeof(Float4)};
        const std::array<Float4, 4> both_suns = {sun[0], sun[2], sun[0], sun[2]};
        const ComPtr<ID3D12Resource> last_sun = default_buffer(both_suns.data(), sizeof(both_suns));
        const std::array<ComPtr<ID3D12Resource>, 2> starts = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT)};
        if (arm.sun) {
          bound["di_sun_origin[0]"] = {starts[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
          bound["di_sun_origin[1]"] = {starts[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
          bound["di_last_sun"] = {last_sun.Get(), DXGI_FORMAT_UNKNOWN, 4, sizeof(Float4)};
        }
        for (size_t step = 0; step < steps.size(); ++step) {
          if (!make_pass(*builds[step], &steps[step])) return false;
          bind_pass(&steps[step], bound);
        }
        std::vector<ListedTorch> torches = list_of_b4();
        if (arm.cells.lights > 128) torches = many;
        torches.resize(arm.cells.lights);
        light_total = std::min(arm.cells.lights, 128u);
        torch_quality = arm.quality;
        lights_all = arm.whole_list;
        // Every torch its own number in the last list, or (shuffled) a new order each frame with its map.
        std::vector<uint32_t> last_place(torches.size());
        std::iota(last_place.begin(), last_place.end(), 0u);
        std::mt19937 shuffle(2536);
        listed_first = arm.first_half;
        whole = torches;
        write_list(whole, last_place);
        listed_first = LISTED_ROOM - listed_first;
        listed_last = static_cast<uint32_t>(whole.size());
        write_list(whole, last_place);
        const std::array<std::array<UINT, 2>, 10> groups = {{POWER_GROUPS[0], POWER_GROUPS[1], POWER_GROUPS[2], POWER_GROUPS[3], {(slots + 63) / 64, 1},
                                                            {WIDTH / 8, HEIGHT / 8}, {WIDTH / 8, HEIGHT / 8}, {WIDTH / 8, HEIGHT / 8},
                                                            {((WIDTH / STEP) + 7) / 8, ((HEIGHT / STEP) + 7) / 8}, {WIDTH / 8, HEIGHT / 8}}};
        bool ran = true;
        for (uint32_t frame = 1; ran && frame <= SETTLE + (BLOCKS * arm.block_frames); ++frame) {
          if (arm.order != List::HELD) {
            std::vector<uint32_t> order(whole.size());
            std::iota(order.begin(), order.end(), 0u);
            std::ranges::shuffle(order, shuffle);
            const std::vector<ListedTorch> last = whole;
            for (size_t at = 0; at < order.size(); ++at) whole[at] = last[order[at]];
            write_list(whole, (arm.order == List::SHUFFLED_NO_MAPS) ? last_place : order);
            if (arm.order == List::SHUFFLED_ONE_MAP) std::ranges::copy(last_place, maps_written);
          }
          for (size_t step = 0; step < steps.size(); ++step) {
            set_constants(&steps[step], frame, ((frame == 1) ? 0u : DI_HISTORY) | DI_NO_BOIL | (arm.sun ? twattila::dlaa_helper::DI_SUN : 0u), RECONSTRUCTED);
            if (arm.sun && steps[step].mapped.contains("DiPass")) {
              using namespace twattila::dlaa_helper;
              const RTXDI_Parameters settings = MakeDiParameters(WithoutSky(FULLSAMPLE_ULTRA), HISTORY_R, DI_NO_BOIL,
                                                                 {.reservoirs = layout, .arrays = arrays(), .permutation_random = frame * 2654435761u});
              set_bytes(&steps[step], "Lights", "di_settings", &settings, sizeof(settings));
              set_bytes(&steps[step], "Settings", "sun_cone", &WIDE_CONE, sizeof(WIDE_CONE));
            }
            // (A pass finds its history by the camera.)
            if (has(steps[step], "Paths", "previous_view_projection")) {
              set_bytes(&steps[step], "Paths", "view_projection", WIDE_CAMERA.data(), sizeof(WIDE_CAMERA));
              set_bytes(&steps[step], "Paths", "previous_view_projection", WIDE_CAMERA.data(), sizeof(WIDE_CAMERA));
            }
            set_bytes(&steps[step], "Lights", "regir", &regir, sizeof(regir));
            set_uint(&steps[step], "Paths", "lights_in_bounce", arm.whole_list ? LIGHTS_ALL : 0u);
          }
          for (size_t step = 0; ran && step < steps.size(); ++step) {
            if (step != MEASURE || frame > SETTLE) ran = dispatch(&steps[step], groups[step][0], groups[step][1]);
          }
          if (frame == 1) {
            // Every pixel's ray starts where the last trace's did: the first frame's origins in both sets (parity 1 writes set 1).
            const std::vector<uint8_t> origins = read_texture(origin_textures[1].Get(), 8);
            fill(origin_textures[0].Get(), origins.data(), 8);
            if (arm.sun) {
              const std::vector<uint8_t> sun_starts = read_texture(starts[1].Get(), 8);
              fill(starts[0].Get(), sun_starts.data(), 8);
            }
            ran = ran && execute();
          }
          last_array = arrays().shadingInputBufferIndex;
          listed_first = LISTED_ROOM - listed_first;
        }
        last_array = 0;
        listed_first = 0;
        light_total = LIGHTS;
        whole.clear();
        torch_quality = twattila::dlaa_helper::TorchQuality::OWN;
        lights_all = true;
        staging.clear();
        if (!ran) return false;
        const std::vector<uint8_t> bytes = read_buffer(output.Get(), 0, zeros.size() * sizeof(Float4));
        found->sums.resize(zeros.size());
        std::memcpy(found->sums.data(), bytes.data(), bytes.size());
        std::array<double, BLOCKS> light_blocks = {};
        std::array<double, BLOCKS> history_blocks = {};
        std::vector<double> noise;
        for (uint32_t pixel = 0; pixel < MEASURED; ++pixel) {
          double sum = 0.0;
          double squares = 0.0;
          for (uint32_t block = 0; block < BLOCKS; ++block) {
            const Float4& part = found->sums[(size_t{block} * MEASURED) + pixel];
            light_blocks[block] += part[0] / static_cast<double>(arm.block_frames);
            history_blocks[block] += part[3] / static_cast<double>(arm.block_frames) / MEASURED;
            sum += part[0];
            squares += part[1];
          }
          const double light = found->sums[pixel][2];
          found->exact += light;
          const double run = double{BLOCKS} * arm.block_frames;
          if (light > 0.0) noise.push_back(std::sqrt(std::max((squares / run) - ((sum / run) * (sum / run)), 0.0)) / light);
        }
        const auto mean_of = [&](const std::array<double, BLOCKS>& blocks, double over, double* mean, double* error) {
          double deviation = 0.0;
          for (const double block : blocks) *mean += block / over / BLOCKS;
          for (const double block : blocks) deviation += ((block / over) - *mean) * ((block / over) - *mean) / (BLOCKS - 1);
          *error = std::sqrt(deviation / BLOCKS);
        };
        mean_of(light_blocks, (found->exact > 0.0) ? found->exact : 1.0, &found->mean, &found->error);
        mean_of(history_blocks, 1.0, &found->history, &found->history_error);
        std::ranges::sort(noise);
        if (!noise.empty()) found->noise = noise[noise.size() / 2];
        return true;
      };
      bool part26 = true;
      Chain held;
      double from_tiles_noise = 0.0;
      for (const Arm& arm : {Arm{{0.5f, 1.7f, 29}, false}, Arm{{0.5f, 1.7f, 29}}, Arm{{0.5f, 1.7f, 128}}, Arm{{0.5f, 1.7f, 1000}}, Arm{{0.5f, 1.7f, 9576}}}) {
        Chain now;
        CHECK(chain(powers_shader, arm, &now, shipped[0]));
        const bool passed = std::abs(now.mean - 1.0) <= 3.0 * now.error && 3.0 * now.error <= 0.005;
        part26 = part26 && passed;
        std::printf("%s 26 the first surfaces' torch light, %u torches from %s, cells of %g m (%u samples a slot): %.5f of the exact sum (standard error %.5f, %.1f of "
                    "them off), a frame's noise %.3f, the reservoirs' M %.3f\n",
                    passed ? "PASS" : "FAIL", arm.cells.lights, arm.whole_list ? "the whole list" : "the tiles' lists", arm.cells.size, arm.cells.samples, now.mean, now.error,
                    std::abs(now.mean - 1.0) / now.error, now.noise, now.history);
        if (!arm.whole_list) from_tiles_noise = now.noise;
        held = std::move(now);
      }
      const Cells most = {0.5f, 1.7f, 9576};
      Chain none;
      Chain halves;
      Chain shuffled;
      Chain one_map;
      Chain no_maps;
      Chain out_sample;
      Chain short_reach;
      CHECK(chain(powers_shader, {{0.5f, 1.7f, 0}}, &none, shipped[0]));
      CHECK(chain(powers_shader, {.cells = most, .first_half = LISTED_ROOM}, &halves, shipped[0]));
      CHECK(chain(powers_shader, {.cells = most, .order = List::SHUFFLED}, &shuffled, shipped[0]));
      CHECK(chain(powers_shader, {.cells = most, .order = List::SHUFFLED_ONE_MAP}, &one_map, shipped[0]));
      CHECK(chain(powers_shader, {.cells = most, .order = List::SHUFFLED_NO_MAPS}, &no_maps, shipped[0]));
      Shader last_sample = with_mutant(shipped[0], L"rt_di_initial.hlsli",
                                       "picked = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(reservoir), false), surface, "
                                       "RTXDI_GetDIReservoirSampleUV(reservoir));",
                                       "picked = last_candidate;");
      last_sample.second = {L"InitialSampling.hlsli", "if (selected) {\n        o_selectedSample = candidateSample;\n    }\n    return true;",
                            "o_selectedSample = candidateSample;\n    return true;"};
      CHECK(chain(powers_shader, {.cells = most}, &out_sample, last_sample));
      CHECK(chain(with_mutant(powers_shader, L"rt_light_pdf.hlsl", TORCH_POWER, " * torch.place.w * torch.place.w * (torch.place.w <= 12.f ? 1.f : 0.f)"), {.cells = most},
                  &short_reach, shipped[0]));
      const bool dark = std::ranges::all_of(none.sums, [](const Float4& sum) { return sum[0] == 0.f && sum[2] == 0.f; });
      const bool same_bits = std::memcmp(halves.sums.data(), held.sums.data(), held.sums.size() * sizeof(Float4)) == 0;
      const auto alike = [&](const Chain& other) {
        return std::abs(other.mean - held.mean) <= 3.0 * std::hypot(other.error, held.error)
               && std::abs(other.history - held.history) <= 3.0 * std::hypot(other.history_error, held.history_error);
      };
      const double noisier = (shuffled.noise / held.noise) - 1.0;
      const double noisier_no_maps = (no_maps.noise / held.noise) - 1.0;
      const auto off = [](const Chain& other) { return std::abs(other.mean - 1.0) > 3.0 * other.error; };
      const bool caught = off(one_map) && noisier_no_maps > 0.1 && off(out_sample) && off(short_reach);
      const bool rest = dark && same_bits && alike(shuffled) && std::abs(noisier) <= 0.02 && caught;
      part26 = part26 && rest;
      std::printf("%s 26 no torch: dark %d; the halves begun the other way round: the same bits %d; shuffled each frame: %.5f (standard error %.5f), M %.3f (%.4f), alike %d (1 "
                  "each), noise %+.4f of it (within 0.02); mutants: with the map back alone %.5f (%.5f), the ray to the last candidate's sample %.5f (%.5f), torches over 12 m "
                  "without a power %.5f (%.5f) (each off 1 by over 3 standard errors), without maps %.5f, noise %+.3f (over 0.1)\n",
                  rest ? "PASS" : "FAIL", dark ? 1 : 0, same_bits ? 1 : 0, shuffled.mean, shuffled.error, shuffled.history, shuffled.history_error, alike(shuffled) ? 1 : 0,
                  noisier, one_map.mean, one_map.error, out_sample.mean, out_sample.error, short_reach.mean, short_reach.error, no_maps.mean, noisier_no_maps);
      // Torch Light Quality's two sets from the tiles' lists and from the whole one: the same bar as the torches' own, the noise told beside theirs.
      // Mutant: the weight divided by the tries once more.
      for (const Cells& cells : {Cells{0.5f, 1.7f, 29}, most}) {
        const bool whole_list = cells.lights > 128;
        for (const auto& [quality, name, from, frames] : {std::tuple{twattila::dlaa_helper::TorchQuality::UNBIASED, "Unbiased", "the whole list", CHAIN_FRAMES * 8},
                                                          std::tuple{twattila::dlaa_helper::TorchQuality::ULTRA, "Ultra", "the cells", CHAIN_FRAMES}}) {
          const Arm arm = {.cells = cells, .whole_list = whole_list, .quality = quality, .block_frames = (whole_list ? frames : CHAIN_FRAMES)};
          Chain now;
          CHECK(chain(powers_shader, arm, &now, shipped[0]));
          bool passed = std::abs(now.mean - 1.0) <= 3.0 * now.error && 3.0 * now.error <= 0.005;
          std::string planted;
          if (!whole_list) {
            Chain divided;
            CHECK(chain(powers_shader, arm, &divided,
                        with_mutant(shipped[0], L"rt_di_initial.hlsli", "RTXDI_FinalizeResampling(reservoir, 1.f, reservoir.M);", "RTXDI_FinalizeResampling(reservoir, 1.f, reservoir.M * (float)tries);")));
            passed = passed && off(divided);
            planted = std::format("; mutant, divided by the tries twice: {:.5f} ({:.5f})", divided.mean, divided.error);
          }
          part26 = part26 && passed;
          std::printf("%s 26 Torch Light Quality %s, %u torches from %s: %.5f of the exact sum (standard error %.5f, %.1f of them off), a frame's noise %.3f (the torches' own %.3f)%s\n",
                      passed ? "PASS" : "FAIL", name, cells.lights, whole_list ? from : "the tiles' lists", now.mean, now.error, std::abs(now.mean - 1.0) / now.error, now.noise,
                      whole_list ? held.noise : from_tiles_noise, planted.c_str());
        }
      }
      // Medium and Fast, over the bare floor and among the walls.
      constexpr double FAST_BAR = 0.02;
      for (const bool among_walls : {false, true}) {
        scene_tlas = (among_walls ? walls : floor_scene).tlas.Get();
        for (const Cells& cells : {Cells{0.5f, 1.7f, 29}, most}) {
          const bool whole_list = cells.lights > 128;
          for (const auto& [quality, name, from] : {std::tuple{twattila::dlaa_helper::TorchQuality::MEDIUM, "Medium", "the cells"},
                                                    std::tuple{twattila::dlaa_helper::TorchQuality::FAST, "Fast", "the power tiles"}}) {
            const bool fast = quality == twattila::dlaa_helper::TorchQuality::FAST;
            const Arm arm = {.cells = cells, .whole_list = whole_list, .quality = quality};
            Chain now;
            CHECK(chain(powers_shader, arm, &now, shipped[0]));
            bool passed = among_walls || (fast ? (std::abs(now.mean - 1.0) <= FAST_BAR) : (std::abs(now.mean - 1.0) <= 3.0 * now.error && 3.0 * now.error <= 0.005));
            std::string planted;
            if (fast && !among_walls) {
              // The first picks' weight a tenth lower, where each way to a list ends.
              const std::string pick = "picked = RAB_SamplePolymorphicLight(RAB_LoadLightInfo(RTXDI_GetDIReservoirLightIndex(reservoir), false), surface, "
                                       "RTXDI_GetDIReservoirSampleUV(reservoir));";
              const std::string finish = "RTXDI_FinalizeResampling(reservoir, 1.f, reservoir.M);";
              const std::string& last_line = (whole_list ? pick : finish);
              const std::string darker_line = last_line + " reservoir.weightSum *= 0.9f;";
              Chain darker;
              CHECK(chain(powers_shader, arm, &darker, with_mutant(shipped[0], L"rt_di_initial.hlsli", last_line.c_str(), darker_line.c_str())));
              passed = passed && std::abs(darker.mean - 1.0) > FAST_BAR;
              planted = std::format("; mutant, its first picks a tenth too dark: {:.5f} ({:.5f}; must be off by over 2 %)", darker.mean, darker.error);
            }
            if (fast && whole_list && !among_walls) {
              Chain without;
              CHECK(chain(with_mutant(powers_shader, L"rt_light_pdf.hlsl", TORCH_POWER, " * torch.place.w * torch.place.w * (torch.place.w <= 12.f ? 1.f : 0.f)"), arm, &without,
                          shipped[0]));
              passed = passed && now.mean - without.mean > 3.0 * std::hypot(now.error, without.error);
              planted += std::format("; mutant, torches over 12 m without a power: {:.5f} ({:.5f}; must be darker)", without.mean, without.error);
            }
            part26 = part26 && passed;
            std::printf("%s 26 Torch Light Quality %s %s, %u torches from %s: %.5f of the exact sum (standard error %.5f), a frame's noise %.3f, the reservoirs' M %.3f%s\n",
                        among_walls ? "TOLD" : (passed ? "PASS" : "FAIL"), name, among_walls ? "among the walls" : "over the bare floor", cells.lights,
                        whole_list ? from : "the tiles' lists", now.mean, now.error, now.noise, now.history, planted.c_str());
          }
        }
      }
      // The sun beside the cells' torches: Ultra's real path in a battle with Torch and Fire Lights "All".
      const std::array<std::array<float, 4>, 2> no_sun = {sun[0], sun[2]};
      const float sun_length = std::sqrt(0.36f + 1.f + 0.04f);
      sun[0] = {0.6f / sun_length, 1.f / sun_length, 0.2f / sun_length, 1.f};
      sun[2] = {2.f * 0.004f, 1.8f * 0.004f, 1.5f * 0.004f, 0.004f};
      fill(sun_texture.Get(), sun.data(), 16);
      CHECK(execute());
      for (const Cells& cells : {Cells{0.5f, 1.7f, 3}, Cells{0.5f, 1.7f, 29}, Cells{0.5f, 1.7f, 9576}}) {
        Chain now;
        CHECK(chain(powers_shader, {.cells = cells, .sun = true}, &now, shipped[0]));
        const bool passed = std::abs(now.mean - 1.0) <= 3.0 * now.error && 3.0 * now.error <= 0.005;
        part26 = part26 && passed;
        std::printf("%s 26 the sun beside %u torches of the whole list, FullSample's Ultra: %.5f of the exact sum (standard error %.5f, %.1f of them off), a frame's noise %.3f\n",
                    passed ? "PASS" : "FAIL", cells.lights, now.mean, now.error, std::abs(now.mean - 1.0) / now.error, now.noise);
      }
      sun[0] = no_sun[0];
      sun[2] = no_sun[1];
      failures += part26 ? 0 : 1;
      light_size = 0.1f;
      sun[1] = {camera[0], camera[1], camera[2], 1.f};
      fill(sun_texture.Get(), sun.data(), 16);
      fill(positions_texture.Get(), positions.data(), 16);
      fill(last_positions_texture.Get(), last_positions.data(), 16);
      CHECK(execute());
    }
    scene_tlas = floor_scene.tlas.Get();
  }

  // 27. The sun 40 degrees off the zenith, its disk's radius 0.02; the plate and the cards 1 m up.
  {
    using namespace twattila::dlaa_helper;
    constexpr uint32_t STEP = 16;
    constexpr uint32_t COLUMNS = WIDTH / STEP;
    constexpr uint32_t MEASURED = COLUMNS * (HEIGHT / STEP);
    constexpr uint32_t SETTLE = 32;
    constexpr uint32_t BLOCKS = 16;
    constexpr uint32_t BLOCK_FRAMES = 32;
    constexpr uint32_t PARITY = 32768;  // rt_camera.hlsli PATH_AMBIENT_PARITY
    constexpr uint32_t SKY_ROWS = 32;
    constexpr uint32_t SKIN_ROWS = 1960;   // from here skin turned 95 degrees off the sun, which its light still reaches
    constexpr uint32_t PLAIN_ROWS = 2040;  // from here surfaces without a light model
    constexpr float CONE = 0.02f;
    constexpr float PLATE_END = 1.2f;  // of its shadow's soft edge, metres
    // The camera of `positions`, 6 m up and looking down, its near plane 0.5 m: the sun's rays leave a surface by its pixel's size.
    constexpr std::array<Float4, 4> LOOKING_DOWN = {{{3.75f, 0.f, 0.f, -6.f}, {0.f, 0.f, -20.f / 3.f, 6.f}, {0.f, -1.f, 0.f, 5.5f}, {0.f, -1.f, 0.f, 6.f}}};
    std::vector<std::array<float, 3>> solid = triangles;
    std::vector<std::array<float, 3>> cards;
    const auto add_quad = [](std::vector<std::array<float, 3>>* to, float x0, float z0, float x1, float z1) {
      const std::array<std::array<float, 3>, 6> quad = {{{x0, 1.f, z0}, {x1, 1.f, z0}, {x1, 1.f, z1}, {x0, 1.f, z0}, {x1, 1.f, z1}, {x0, 1.f, z1}}};
      to->insert(to->end(), quad.begin(), quad.end());
    };
    add_quad(&solid, 0.9f, 0.4f, 1.5f, 1.8f);
    constexpr float CARD = 0.015f;
    for (int row = 0; row < 94; ++row) {
      for (int column = row % 2; column < 54; column += 2) {
        const float x = 2.f + (CARD * static_cast<float>(column));
        const float z = 0.4f + (CARD * static_cast<float>(row));
        add_quad(&cards, x, z, x + CARD, z + CARD);
      }
    }
    Scene shade_scene;
    CHECK(make_scene(solid, &shade_scene, cards));
    scene_tlas = shade_scene.tlas.Get();
    std::vector<std::array<float, 4>> sunny_positions = positions;
    std::fill_n(sunny_positions.begin(), size_t{SKY_ROWS} * WIDTH, std::array<float, 4>{});
    std::vector<std::array<uint32_t, 4>> sunny_surface = surface;
    for (size_t pixel = size_t{SKIN_ROWS} * WIDTH; pixel < size_t{PLAIN_ROWS} * WIDTH; ++pixel) {
      sunny_surface[pixel][0] = (sunny_surface[pixel][0] & 0xFF000000u) | 17u | (186u << 8) | (102u << 16);
      sunny_surface[pixel][3] = 3;
    }
    for (size_t pixel = size_t{PLAIN_ROWS} * WIDTH; pixel < sunny_surface.size(); ++pixel) sunny_surface[pixel][3] = 0;
    std::vector<std::array<float, 4>> sunny = sun;
    const float length = std::sqrt(0.36f + 1.f + 0.04f);
    sunny[0] = {0.6f / length, 1.f / length, 0.2f / length, 1.f};
    sunny[1] = {camera[0], camera[1], camera[2], 1.f};
    sunny[2] = {2.f * 0.004f, 1.8f * 0.004f, 1.5f * 0.004f, 0.004f};
    const auto kept_lights = lights;
    const auto kept_colours = colours;
    const auto kept_lists = tile_lists;
    for (uint32_t light = 0; light < 29; ++light) {
      lights[light] = {0.3f + (0.09f * static_cast<float>(light)), 1.6f, 0.2f + (0.05f * static_cast<float>((light * 11) % 29)), 20.f};
      colours[light] = {1.f, 0.6f, 0.3f, 1.f};
    }
    light_size = 0.f;
    ComPtr<ID3D12Resource> share = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
    // The trace's own shadow, another one each frame.
    std::array<ComPtr<ID3D12Resource>, 2> seen_textures = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM), texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM)};
    std::array<ComPtr<ID3D12Resource>, 2> starts = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT)};
    fill(seen_textures[0].Get(), std::vector<uint8_t>(size_t{WIDTH} * HEIGHT, 77).data(), 1);
    fill(seen_textures[1].Get(), std::vector<uint8_t>(size_t{WIDTH} * HEIGHT, 120).data(), 1);
    fill(positions_texture.Get(), sunny_positions.data(), 16);
    fill(last_positions_texture.Get(), sunny_positions.data(), 16);
    fill(surface_texture.Get(), sunny_surface.data(), 16);
    fill(previous_surface_texture.Get(), sunny_surface.data(), 16);
    fill(sun_texture.Get(), sunny.data(), 16);
    CHECK(execute());

    enum Class : size_t { OPEN, SOFT, CARDS, SHADOW, CLASSES };
    constexpr std::array<const char*, CLASSES> CLASS_NAMES = {"open sun", "soft edge", "between the cards", "shadow"};
    struct Found {
      std::array<uint32_t, CLASSES> pixels = {};
      std::array<double, CLASSES> mean = {};   // the frames' light over the exact light (without any: the light itself)
      std::array<double, CLASSES> error = {};
      std::array<double, CLASSES> noise = {};  // a frame's deviation over the class's exact light
      uint32_t unpromised = 0;
      double plain = 0.0;  // the pixels without a memory: K's mean over the exact V's
      double skin = 0.0;   // the skin's
      uint32_t skin_dark = 0;  // its pixels the whole sun gives nothing (none)
      double most = 0.0;   // the largest mean K of a pixel
    };
    const auto measure = [&](uint32_t torches, const std::array<Shader, 4>& shaders, const DiPreset& preset, Found* found, bool shuffled = false) {
      const Shader sums_build = {.file = L"..\\..\\..\\..\\test\\tw_rt_di\\di_probe.hlsl",
                                 .defines = {L"PATH_DI", L"PROBE_SUN", L"BLOCK_FRAMES=" + std::to_wstring(BLOCK_FRAMES), L"FIRST_FRAME=" + std::to_wstring(SETTLE + 1),
                                             L"STEP=" + std::to_wstring(STEP)}};
      const std::array<const Shader*, 5> builds = {&shaders[0], &shaders[1], &shaders[2], &shaders[3], &sums_build};
      for (auto& tile_list : tile_lists) {
        tile_list.resize(torches);
        std::iota(tile_list.begin(), tile_list.end(), 0u);
      }
      std::vector<uint32_t> mask;
      std::vector<std::array<uint32_t, 4>> members;
      mask_and_members(false, &mask, &members);
      fill(mask_texture.Get(), mask.data(), 4);
      fill(members_texture.Get(), members.data(), 16);
      const std::vector<Float4> zeros(size_t{MEASURED} * BLOCKS * 2);
      const ComPtr<ID3D12Resource> output = default_buffer(zeros.data(), zeros.size() * sizeof(Float4));
      const std::array<Float4, 4> no_sun = {};
      const ComPtr<ID3D12Resource> last_sun = default_buffer(no_sun.data(), sizeof(no_sun));
      std::map<std::string, Bound> bound = di_bound();
      bound["sun_share"] = {share.Get(), DXGI_FORMAT_R16G16_FLOAT};
      bound["visibility"] = {seen_textures[0].Get(), DXGI_FORMAT_R8_UNORM};
      bound["di_sun_origin[0]"] = {starts[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_sun_origin[1]"] = {starts[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_last_sun"] = {last_sun.Get(), DXGI_FORMAT_UNKNOWN, 4, sizeof(Float4)};
      bound["probe_out"] = {output.Get(), DXGI_FORMAT_UNKNOWN, MEASURED * BLOCKS * 2, sizeof(Float4)};
      std::array<Pass, 5> steps;
      for (size_t step = 0; step < steps.size(); ++step) {
        if (!make_pass(*builds[step], &steps[step])) return false;
        bind_pass(&steps[step], bound);
      }
      light_total = torches;
      std::vector<uint32_t> last_place(torches);
      std::iota(last_place.begin(), last_place.end(), 0u);
      whole = list_of_b4();
      whole.resize(torches);
      listed_first = 0;
      write_list(whole, last_place);
      listed_first = LISTED_ROOM;
      listed_last = torches;
      write_list(whole, last_place);
      bool ran = true;
      std::mt19937 shuffle(2545);
      for (uint32_t frame = 1; ran && frame <= SETTLE + (BLOCKS * BLOCK_FRAMES); ++frame) {
        if (shuffled) {
          std::vector<uint32_t> order(torches);
          std::iota(order.begin(), order.end(), 0u);
          std::ranges::shuffle(order, shuffle);
          const std::vector<ListedTorch> last = whole;
          for (size_t at = 0; at < order.size(); ++at) whole[at] = last[order[at]];
          write_list(whole, order);
        }
        bound["visibility"].resource = seen_textures[frame % 2].Get();
        for (const size_t step : {size_t{3}, size_t{4}}) bind_pass(&steps[step], bound);
        const RTXDI_Parameters settings =
            MakeDiParameters(preset, HISTORY_R, 0, {.reservoirs = layout, .arrays = arrays(), .permutation_random = frame * 2654435761u});
        for (Pass& step : steps) {
          set_constants(&step, frame, ((frame == 1) ? 0u : DI_HISTORY) | DI_SUN, RECONSTRUCTED);
          set_bytes(&step, "Lights", "di_settings", &settings, sizeof(settings));
          set_bytes(&step, "Settings", "sun_cone", &CONE, sizeof(CONE));
          set_uint(&step, "Paths", "path_flags", (frame % 2 == 0) ? PARITY : 0u);
          set_bytes(&step, "Paths", "view_projection", LOOKING_DOWN.data(), sizeof(LOOKING_DOWN));
          set_bytes(&step, "Paths", "previous_view_projection", LOOKING_DOWN.data(), sizeof(LOOKING_DOWN));
        }
        for (size_t step = 0; ran && step < steps.size(); ++step) {
          if (step + 1 < steps.size()) {
            ran = dispatch(&steps[step]);
          } else if (frame > SETTLE) {
            ran = dispatch(&steps[step], (COLUMNS + 7) / 8, ((HEIGHT / STEP) + 7) / 8);
          }
        }
        last_array = arrays().shadingInputBufferIndex;
        listed_first = LISTED_ROOM - listed_first;
      }
      last_array = 0;
      listed_first = 0;
      light_total = LIGHTS;
      whole.clear();
      staging.clear();
      if (!ran) return false;
      std::vector<Float4> sums(zeros.size());
      const std::vector<uint8_t> bytes = read_buffer(output.Get(), 0, zeros.size() * sizeof(Float4));
      std::memcpy(sums.data(), bytes.data(), bytes.size());
      constexpr double RUN = double{BLOCKS} * BLOCK_FRAMES;
      std::array<std::array<double, BLOCKS>, CLASSES> blocks = {};
      std::array<double, CLASSES> exact = {};
      double plain = 0.0;
      double plain_exact = 0.0;
      double skin = 0.0;
      double skin_exact = 0.0;
      for (uint32_t pixel = 0; pixel < MEASURED; ++pixel) {
        const uint32_t row = ((pixel / COLUMNS) * STEP) + (STEP / 2);
        const Float4& truth = sums[(size_t{pixel} * 2) + 1];
        double sum = 0.0;
        double squares = 0.0;
        double factor = 0.0;
        for (uint32_t block = 0; block < BLOCKS; ++block) {
          const size_t at = ((size_t{block} * MEASURED) + pixel) * 2;
          sum += sums[at][0];
          squares += sums[at][1];
          factor += sums[at][2];
          found->unpromised += static_cast<uint32_t>(sums[at + 1][3]);
        }
        if (row < SKY_ROWS) continue;
        if (row >= PLAIN_ROWS) {
          plain += factor / RUN;
          plain_exact += truth[0];
          continue;
        }
        if (row >= SKIN_ROWS) {
          skin += factor / RUN;
          skin_exact += truth[0];
          found->skin_dark += (truth[1] > 0.f) ? 0 : 1;
          continue;
        }
        found->most = std::max(found->most, factor / RUN);
        const bool under_plate = (static_cast<float>(((pixel % COLUMNS) * STEP) + (STEP / 2)) * SPACING) < PLATE_END;
        const Class kind = (truth[0] >= 1.f) ? OPEN : ((truth[0] <= 0.f) ? SHADOW : (under_plate ? SOFT : CARDS));
        ++found->pixels[kind];
        exact[kind] += (double{truth[0]} * truth[1]) + truth[2];
        for (uint32_t block = 0; block < BLOCKS; ++block) blocks[kind][block] += sums[((size_t{block} * MEASURED) + pixel) * 2][0] / double{BLOCK_FRAMES};
        found->noise[kind] += std::sqrt(std::max((squares / RUN) - ((sum / RUN) * (sum / RUN)), 0.0));
      }
      found->plain = plain / plain_exact;
      found->skin = skin / skin_exact;
      for (size_t kind = 0; kind < CLASSES; ++kind) {
        const double over = (exact[kind] > 0.0) ? exact[kind] : 1.0;
        for (const double block : blocks[kind]) found->mean[kind] += block / over / BLOCKS;
        double deviation = 0.0;
        for (const double block : blocks[kind]) deviation += ((block / over) - found->mean[kind]) * ((block / over) - found->mean[kind]) / (BLOCKS - 1);
        found->error[kind] = std::sqrt(deviation / BLOCKS);
        found->noise[kind] /= over;
      }
      return true;
    };
    const auto set_for = [](uint32_t torches) { return WithoutSky((torches == 0) ? FULLSAMPLE_ULTRA : FULLSAMPLE_UNBIASED); };
    // The means off their bar, by class (a shadow without torches: any light at all).
    const auto off = [&](uint32_t torches, const Found& found, size_t kind) {
      if (kind == SHADOW && torches == 0) return found.mean[kind] != 0.0;
      return std::abs(found.mean[kind] - 1.0) + (3.0 * found.error[kind]) > ((kind == OPEN) ? 0.005 : 0.01);
    };
    const auto say = [&](const Found& found) {
      std::string line;
      for (size_t kind = 0; kind < CLASSES; ++kind) {
        line += std::format("; {} ({} px) {:.5f} (standard error {:.5f}), noise {:.4f}", CLASS_NAMES[kind], found.pixels[kind], found.mean[kind], found.error[kind],
                            found.noise[kind]);
      }
      return line + std::format("; shares not as promised {}; without a memory {:.4f}; skin turned off the sun {:.4f} (no light at {}); most mean K {:.1f}", found.unpromised, found.plain, found.skin,
                                found.skin_dark, found.most);
    };
    std::map<uint32_t, Found> right;
    bool part27 = true;
    for (const uint32_t torches : {0u, 3u, 29u}) {
      Found& now = right[torches];
      CHECK(measure(torches, shipped, set_for(torches), &now));
      bool passed = now.unpromised == 0 && std::abs(now.plain - 1.0) <= 0.01 && std::abs(now.skin - 1.0) <= 0.01 && now.skin_dark == 0 && (torches != 0 || now.noise[OPEN] <= 0.02);
      for (size_t kind = 0; kind < CLASSES; ++kind) passed = passed && now.pixels[kind] >= 300 && !off(torches, now, kind);
      part27 = part27 && passed;
      std::printf("%s 27 the sun beside %u torches%s\n", passed ? "PASS" : "FAIL", torches, say(now).c_str());
    }
    // The torches in another order each frame: the same means and noise.
    {
      Found shuffled;
      CHECK(measure(29, shipped, set_for(29), &shuffled, true));
      const double noisier = (shuffled.noise[OPEN] / right[29].noise[OPEN]) - 1.0;
      bool passed = shuffled.unpromised == 0 && std::abs(noisier) <= 0.02;
      for (size_t kind = 0; kind < CLASSES; ++kind) passed = passed && !off(29, shuffled, kind);
      part27 = part27 && passed;
      std::printf("%s 27 29 torches shuffled each frame, noise in the open sun %+.4f of the kept order's (within 0.02)%s\n", passed ? "PASS" : "FAIL", noisier, say(shuffled).c_str());
      // The same torches under a sun without light: what of the noise is the torches' own (told).
      const std::array<float, 4> light = sunny[2];
      sunny[2] = {0.f, 0.f, 0.f, light[3]};
      fill(sun_texture.Get(), sunny.data(), 16);
      CHECK(execute());
      Found dark;
      CHECK(measure(29, shipped, set_for(29), &dark));
      sunny[2] = light;
      fill(sun_texture.Get(), sunny.data(), 16);
      CHECK(execute());
      bool alone = dark.most == 0.0;
      for (size_t kind = 0; kind < CLASSES; ++kind) alone = alone && !off(29, dark, kind);
      part27 = part27 && alone;
      std::printf("%s 27 29 torches, the sun without light%s\n", alone ? "PASS" : "FAIL", say(dark).c_str());
    }
    constexpr size_t NO_PASS = 4;
    constexpr size_t EVERY_PASS = 5;
    struct Fault {
      const char* name;
      uint32_t torches;
      size_t pass;  // shipped's; NO_PASS: the set alone, EVERY_PASS
      const wchar_t* file = nullptr;
      const char* from = nullptr;
      const char* to = nullptr;
    };
    constexpr const char* SOLID = "return SunSeenConservative(surface.sun_origin, light_sample.direction, surface.face);";
    constexpr const char* SOLID_LAST = "return SunSeenConservative(last_place ? previous.sun_origin : current.sun_origin, light_sample.direction, face, last_scene);";
    // The exact ray in the solid one's place (cards block it).
    const std::string exact_ray = "RayDesc ray; ray.Origin = START; ray.Direction = light_sample.direction; ray.TMin = 0.f; ray.TMax = 1.0e4f; "
                                  "RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q; q.TraceRayInline(scene, 0, SUN_RAYS_GRASS_APART, ray); "
                                  "q.Proceed(); return q.CommittedStatus() != COMMITTED_TRIANGLE_HIT; }";
    const auto exact_from = [&](std::string_view start) {
      std::string text = "{ " + exact_ray;
      return text.replace(text.find("START"), 5, start);
    };
    const std::string first_exact = exact_from("surface.sun_origin");
    const std::string last_exact = exact_from("previous.sun_origin");
    const std::array<Fault, 8> faults = {{
        {"K kept from the frame before", 3, 3, L"rt_di_shade.hlsl", "  sun_share[pixel] = DiRounded(", "  if ((frame & 1u) == 0u) sun_share[pixel] = DiRounded("},
        {"K kept where a torch was", 3, 3, L"rt_di_shade.hlsl", "share = float2(0.f, visibility[pixel]);", "share = visibility[pixel];"},
        {"blocked light thrown out of the memory", 0, 3, L"rt_di_shade.hlsl", "      share = float2(in_memory ?",
         "      if (in_memory && seen <= 0.f) RTXDI_StoreDIReservoir(RTXDI_EmptyDIReservoir(), DiReservoirParameters(), pixel, DI_SHADE_ARRAY);\n      share = float2(in_memory ?"},
        {"the neighbours without a ray", 0, NO_PASS},
        {"the last sun not found", 0, 1, L"rt_di_surface.hlsli", "result.toward = last ? di_last_sun[2u * (1u - DiParity())] : sun[uint2(0, 0)];",
         "result.toward = last ? 0.f : sun[uint2(0, 0)];"},
        {"the first pick's ray exact", 0, 0, BRIDGE, SOLID, first_exact.c_str()},
        {"the last frame's ray exact", 0, 1, BRIDGE, SOLID_LAST, last_exact.c_str()},
        {"the sun's colour with its scale", 3, EVERY_PASS, BRIDGE, "const float3 colour = given.light.rgb / given.light.w;", "const float3 colour = given.light.rgb;"},
    }};
    for (const Fault& fault : faults) {
      std::array<Shader, 4> shaders = shipped;
      DiPreset preset = set_for(fault.torches);
      if (fault.pass == NO_PASS) {
        preset.neighbour_test = ReuseTest::SURFACE;
      } else if (fault.pass == EVERY_PASS) {
        for (Shader& shader : shaders) shader = with_mutant(shader, fault.file, fault.from, fault.to);
      } else {
        shaders[fault.pass] = with_mutant(shipped[fault.pass], fault.file, fault.from, fault.to);
      }
      Found now;
      CHECK(measure(fault.torches, shaders, preset, &now));
      std::string by;
      if (now.unpromised != 0) by += " the shares promised;";
      for (size_t kind = 0; kind < CLASSES; ++kind) {
        if (off(fault.torches, now, kind)) by += std::format(" mean, {};", CLASS_NAMES[kind]);
        if (now.noise[kind] > std::max(1.2 * right[fault.torches].noise[kind], 0.02)) by += std::format(" noise, {};", CLASS_NAMES[kind]);
      }
      part27 = part27 && !by.empty();
      std::printf("%s 27 mutant (%s, %u torches), caught by:%s%s\n", by.empty() ? "FAIL" : "PASS", fault.name, fault.torches, by.empty() ? " nothing" : by.c_str(),
                  say(now).c_str());
    }
    failures += part27 ? 0 : 1;

    // 28. Part 27's scene as a body that comes 2 cm a frame toward the sun: seen from it the last trace's surfaces lie 2 cm lower.
    {
      constexpr float COMES = 0.02f;
      constexpr float CREEPS = 0.003f;  // over what a start leaning LOW stands off the floor (9 mm x its cosine), under half its length
      constexpr float LOW = 1.396f;
      // The last trace's surfaces `by` metres lower.
      const auto lower = [&](float by) {
        std::vector<std::array<float, 4>> came = sunny_positions;
        for (size_t pixel = size_t{SKY_ROWS} * WIDTH; pixel < came.size(); ++pixel) {
          came[pixel][1] -= by;
          came[pixel][3] = std::hypot(came[pixel][0] - camera[0], camera[1] + by, came[pixel][2] - camera[2]);
        }
        fill(last_positions_texture.Get(), came.data(), 16);
        return execute();
      };
      // The pixels SurfaceGone calls moved, their rays' starts leaning `lean` off the normal: the floor's under 9 x 9 of the picture's.
      const Shader moved_shader = probe_shader({L"PROBE_MOVED", L"DI_CONSERVATIVE"});
      const auto moved_pixels = [&](const Shader& shader, float lean, uint32_t* moved, uint32_t* seeing = nullptr, uint32_t* as_today = nullptr) {
        std::vector<Float4> asked;
        for (uint32_t y = 1; y <= 9; ++y) {
          for (uint32_t x = 1; x <= 9; ++x) {
            asked.push_back({static_cast<float>(x * WIDTH / 10), static_cast<float>(y * HEIGHT / 10), std::sin(lean), std::cos(lean)});
            asked.push_back({});
          }
        }
        std::vector<Float4> results;
        if (!probe(shader, asked, RECONSTRUCTED, &results, 0, LOOKING_DOWN)) return false;
        *moved = static_cast<uint32_t>(std::ranges::count_if(results, [](const Float4& result) { return result[0] != 0.f; }));
        if (seeing != nullptr) *seeing = static_cast<uint32_t>(std::ranges::count_if(results, [](const Float4& result) { return result[1] != 0.f; }));
        if (as_today != nullptr) {
          *as_today = static_cast<uint32_t>(std::ranges::count_if(results, [](const Float4& result) { return std::abs(result[2] - 1.f) <= 1e-6f && result[3] <= 1e-6f; }));
        }
        return true;
      };
      uint32_t weighed_still = 0;
      uint32_t weighed_coming = 0;
      uint32_t weighed_last = 0;
      uint32_t placed_last = 0;
      light_size = 0.1f;  // the torch's sphere: its point goes with the surface it is asked for
      listed_last = LIGHTS;
      uint32_t moved_still = 0;
      uint32_t moved_still_low = 0;
      uint32_t moved_coming = 0;
      uint32_t moved_creeping = 0;
      uint32_t moved_by_length = 0;
      uint32_t moved_blind = 0;
      uint32_t torch_still = 0;
      uint32_t torch_coming = 0;
      uint32_t torch_blind = 0;
      CHECK(moved_pixels(moved_shader, 0.f, &moved_still, &torch_still, &weighed_still));
      CHECK(moved_pixels(moved_shader, LOW, &moved_still_low));
      CHECK(lower(CREEPS));
      CHECK(moved_pixels(moved_shader, LOW, &moved_creeping));
      CHECK(moved_pixels(with_mutant(moved_shader, L"rt_camera.hlsli", "abs(dot(start - place.xyz, normal))", "length(start - place.xyz)"), LOW, &moved_by_length));
      CHECK(lower(COMES));
      CHECK(moved_pixels(moved_shader, 0.f, &moved_coming, &torch_coming, &weighed_coming));
      uint32_t ignored = 0;
      CHECK(moved_pixels(with_mutant(moved_shader, BRIDGE, "surface = DiMovedSurface(surface);  // the target", "{}"), 0.f, &ignored, nullptr, &weighed_last));
      CHECK(moved_pixels(with_mutant(moved_shader, BRIDGE, "surface = DiMovedSurface(surface);  // the light's point", "{}"), 0.f, &ignored, nullptr, &placed_last));
      CHECK(moved_pixels(with_mutant(moved_shader, BRIDGE, "return DiVisible(last_place ? DiStart(previous, light_sample) : DiStart(DiMovedSurface(previous), light_sample), light_sample.position, face, last_scene);",
                                     "return DiVisible(previous.origin, light_sample.position, face, last_scene);"),
                         0.f, &moved_blind, &torch_blind));
      bool part28 = moved_still == 0 && moved_still_low == 0 && moved_coming == 81 && moved_creeping == 81 && moved_by_length != 81;
      std::printf("%s 28 of 81 pixels %u and %u moved on a still body (must be 0), %u on one that comes toward the sun (81), %u on one that comes 3 mm, its starts 80 "
                  "degrees off the normal (81); mutant (the starts' length) %u (not 81)\n",
                  part28 ? "PASS" : "FAIL", moved_still, moved_still_low, moved_coming, moved_creeping, moved_by_length);
      const bool torches_seen = torch_still == 81 && torch_coming == 81 && torch_blind == 0;
      part28 = part28 && torches_seen;
      std::printf("%s 28 a torch over it: seen by the history of %u of 81 pixels still, %u coming (81); mutant (the last trace's start) %u (0)\n",
                  torches_seen ? "PASS" : "FAIL", torch_still, torch_coming, torch_blind);
      light_size = 0.f;
      const bool weighed_today = weighed_still == 81 && weighed_coming == 81 && weighed_last == 0 && placed_last == 0;
      part28 = part28 && weighed_today;
      std::printf("%s 28 the history's torch weighed at today's place: %u of 81 pixels still, %u coming (81); mutants: the target at the last place %u, the torch's point "
                  "%u (0 each)\n",
                  weighed_today ? "PASS" : "FAIL", weighed_still, weighed_coming, weighed_last, placed_last);
      for (const uint32_t torches : {0u, 29u}) {
        Found now;
        CHECK(measure(torches, shipped, set_for(torches), &now));
        const bool passed = now.unpromised == 0 && now.pixels[OPEN] >= 300 && !off(torches, now, OPEN) && (torches != 0 || now.noise[OPEN] <= 0.02);
        part28 = part28 && passed;
        std::printf("%s 28 a body that comes toward the sun, %u torches (judged: the open sun; told: its soft edge, "
                    "whose loss is RTXPT's and Remix's without last frame's scene)%s\n", passed ? "PASS" : "FAIL", torches, say(now).c_str());
      }
      std::array<Shader, 4> last_start = shipped;
      last_start[1] = with_mutant(shipped[1], BRIDGE, SOLID_LAST, "return SunSeenConservative(previous.sun_origin, light_sample.direction, previous.face);");
      Found flickers;
      CHECK(measure(0, last_start, set_for(0), &flickers));
      const bool caught = flickers.noise[OPEN] > 0.02;
      part28 = part28 && caught;
      std::printf("%s 28 mutant (the last trace's start), noise in the open sun over 0.02%s\n", caught ? "PASS" : "FAIL", say(flickers).c_str());
      failures += part28 ? 0 : 1;
    }

    // 30. Red cloth 8 cm over the floor, near enough to show its colour (the guide's) there: K 0.35 and 1 - its filter under it.
    {
      constexpr float CLOTH_SEEN = 0.35f;  // rt_scene.hlsli THIN_TRANSMITTANCE
      constexpr uint32_t CLOTH = 16u | 33554432u;  // rt_scene.hlsli CLOTH_LIGHT, rt_sun.hlsli SHEETS_MET
      constexpr uint32_t TINTED = 1048576u | 2097152u;  // rt_camera.hlsli PATH_TINT, PATH_TINT_GUIDES
      std::vector<std::array<float, 3>> low;
      add_quad(&low, 0.9f, 0.4f, 1.5f, 1.8f);
      for (std::array<float, 3>& corner : low) corner[1] = 0.08f;
      Scene cloth_scene;
      CHECK(make_scene(triangles, &cloth_scene, low));
      scene_tlas = cloth_scene.tlas.Get();
      const std::array<std::array<uint32_t, 4>, 2> cloth = {{{}, {0, 0, 2u << 16, 0}}};  // the floor, RECORD_THIN
      const ComPtr<ID3D12Resource> kinds_of_things = default_buffer(cloth.data(), sizeof(cloth));
      const ComPtr<ID3D12Resource> guide = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const ComPtr<ID3D12Resource> tint = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
      fill(guide.Get(), std::vector<Float4>(size_t{WIDTH} * HEIGHT, {204.f / 255.f, 51.f / 255.f, 24.f / 255.f, 1.f}).data(), 16);  // in whole bytes, as rt_sun.hlsli ThinColour reads it
      CHECK(execute());
      const std::array<Float4, 4> no_sun = {};
      const ComPtr<ID3D12Resource> last_sun = default_buffer(no_sun.data(), sizeof(no_sun));
      std::map<std::string, Bound> bound = di_bound();
      bound["sun_share"] = {share.Get(), DXGI_FORMAT_R16G16_FLOAT};
      bound["sun_share_tint"] = {tint.Get(), DXGI_FORMAT_R8G8B8A8_UNORM};
      bound["guide_albedo"] = {guide.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT};
      bound["records"] = {kinds_of_things.Get(), DXGI_FORMAT_R32G32B32A32_UINT, 2};
      bound["visibility"] = {seen_textures[0].Get(), DXGI_FORMAT_R8_UNORM};
      bound["di_sun_origin[0]"] = {starts[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_sun_origin[1]"] = {starts[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
      bound["di_last_sun"] = {last_sun.Get(), DXGI_FORMAT_UNKNOWN, 4, sizeof(Float4)};
      // The mean K and colour over 64 x 64 pixels under the cloth's middle and beside it.
      const auto shades = [&](const Shader& last_pass, std::array<std::array<double, 4>, 2>* found) {
        std::array<Pass, 4> steps;
        for (size_t step = 0; step < steps.size(); ++step) {
          if (!make_pass((step == 3) ? last_pass : shipped[step], &steps[step])) return false;
          bind_pass(&steps[step], bound);
        }
        light_total = 0;
        const RTXDI_Parameters settings = MakeDiParameters(set_for(0), HISTORY_R, 0, {.reservoirs = layout, .arrays = arrays(), .permutation_random = 1u});
        for (Pass& step : steps) {
          set_constants(&step, 1, DI_SUN, RECONSTRUCTED | CLOTH);
          set_bytes(&step, "Lights", "di_settings", &settings, sizeof(settings));
          set_bytes(&step, "Settings", "sun_cone", &CONE, sizeof(CONE));
          set_uint(&step, "Paths", "path_flags", TINTED);
          set_bytes(&step, "Paths", "view_projection", LOOKING_DOWN.data(), sizeof(LOOKING_DOWN));
          set_bytes(&step, "Paths", "previous_view_projection", LOOKING_DOWN.data(), sizeof(LOOKING_DOWN));
          if (!dispatch(&step)) return false;
        }
        light_total = LIGHTS;
        const std::vector<uint8_t> shares = read_texture(share.Get(), 4);
        const std::vector<uint8_t> filters = read_texture(tint.Get(), 4);
        for (size_t place_of = 0; place_of < 2; ++place_of) {
          const uint32_t left = (place_of == 0) ? 1350u : 3000u;  // x 1.13 m, 2.5 m
          for (uint32_t y = 1300; y < 1364; ++y) {
            for (uint32_t x = left; x < left + 64; ++x) {
              const size_t pixel = (size_t{y} * WIDTH) + x;
              (*found)[place_of][0] += half(shares, pixel * 2) / 4096.0;
              for (size_t channel = 0; channel < 3; ++channel) (*found)[place_of][channel + 1] += filters[(pixel * 4) + channel] / 255.0 / 4096.0;
            }
          }
        }
        return true;
      };
      const auto as_promised = [&](const std::array<std::array<double, 4>, 2>& found) {
        constexpr std::array<std::array<double, 4>, 2> PROMISED = {{{CLOTH_SEEN, 0.0, 0.75, 1.0 - (24.0 / 204.0)}, {1.0, 0.0, 0.0, 0.0}}};
        bool good = true;
        for (size_t place_of = 0; place_of < 2; ++place_of) {
          for (size_t value = 0; value < 4; ++value) good = good && std::abs(found[place_of][value] - PROMISED[place_of][value]) <= ((value == 0) ? 0.01 : 0.003);
        }
        return good;
      };
      std::array<std::array<double, 4>, 2> found = {};
      std::array<std::array<double, 4>, 2> planted = {};
      CHECK(shades(shipped[3], &found));
      CHECK(shades(with_mutant(shipped[3], L"rt_di_shade.hlsl", "float4(1.f - colour, ((di_flags", "float4(colour, ((di_flags"), &planted));
      const bool part30 = as_promised(found) && !as_promised(planted);
      std::printf("%s 30 under red cloth K %.4f, its colour %.4f, %.4f, %.4f (0.35; 0, 0.75, 0.8824), beside it K %.4f, %.4f, %.4f, %.4f (1; 0, 0, 0); mutant (the filter itself) caught %d\n",
                  part30 ? "PASS" : "FAIL", found[0][0], found[0][1], found[0][2], found[0][3], found[1][0], found[1][1], found[1][2], found[1][3], as_promised(planted) ? 0 : 1);
      failures += part30 ? 0 : 1;
    }
    lights = kept_lights;
    colours = kept_colours;
    tile_lists = kept_lists;
    light_size = 0.1f;
    scene_tlas = floor_scene.tlas.Get();
    fill(positions_texture.Get(), positions.data(), 16);
    fill(last_positions_texture.Get(), last_positions.data(), 16);
    fill(surface_texture.Get(), surface.data(), 16);
    fill(previous_surface_texture.Get(), surface.data(), 16);
    fill(sun_texture.Get(), sun.data(), 16);
    CHECK(execute());
  }

  // 24. The camera 6 m over the floor's middle, then 6 cm and 6 mm high, 1 m off its left edge.
  {
    const std::array<std::array<float, 3>, 3> cameras = {{{1.6f, 6.f, 0.9f}, {-1.f, 0.06f, 0.9f}, {-1.f, 0.006f, 0.9f}}};
    constexpr float TILT = std::numbers::pi_v<float> / 6.f;
    std::vector<Float4> pixels;
    for (const uint32_t y : {0u, HEIGHT / 2, HEIGHT - 1}) {
      for (const uint32_t x : {0u, WIDTH / 2, WIDTH - 1}) {
        pixels.push_back({static_cast<float>(x), static_cast<float>(y), 0.f, 0.f});
        pixels.push_back({std::sin(TILT), std::cos(TILT), 0.f, 0.f});
      }
    }
    struct Tests {
      uint32_t wrong = 0;       // of the 27: the depth's test
      uint32_t wrong_rest = 0;  // the normal's test or the length
    };
    std::array<std::array<double, 2>, 3> cosines = {};  // each camera's least and greatest
    const auto history_tests = [&](const Shader& shader, Tests* found) {
      for (size_t at = 0; at < cameras.size(); ++at) {
        const auto& [eye_x, eye_y, eye_z] = cameras[at];
        sun[1] = {eye_x, eye_y, eye_z, 1.f};
        fill(sun_texture.Get(), sun.data(), 16);
        std::vector<Float4> results;
        if (!execute() || !probe(shader, pixels, RECONSTRUCTED, &results)) return false;
        cosines[at] = {1.0, 0.0};
        for (size_t pixel = 0; pixel < results.size(); ++pixel) {
          const double across = ((pixels[pixel * 2][0] + 0.5) * SPACING) - eye_x;
          const double along = ((pixels[pixel * 2][1] + 0.5) * SPACING) - eye_z;
          const double cosine = eye_y / std::hypot(across, double{eye_y}, along);
          const double expected = 0.01 / std::max(cosine, 0.01);
          cosines[at] = {std::min(cosines[at][0], cosine), std::max(cosines[at][1], cosine)};
          found->wrong += (std::abs((results[pixel][0] / expected) - 1.0) <= 1e-3) ? 0 : 1;
          found->wrong_rest += (results[pixel][1] == 0.8f && results[pixel][2] == static_cast<float>(HISTORY_FRAMES)) ? 0 : 1;
        }
      }
      return true;
    };
    const Shader shader = probe_shader({L"PROBE_HISTORY_TESTS"});
    constexpr const char* DEPTH_TEST = "parameters.depthThreshold /= max(abs(dot(view, geometry_normal)), 0.01f);";
    Tests tests;
    Tests no_cosine;
    Tests light_normal;
    Tests no_floor;
    CHECK(history_tests(shader, &tests));
    CHECK(history_tests(with_mutant(shader, BRIDGE, DEPTH_TEST, ""), &no_cosine));
    constexpr const char* PLANE = "plane ? SurfaceNormalOf(at, float4(surface.position, surface.depth), neighbours) : surface.normal";
    CHECK(history_tests(with_mutant(shader, BRIDGE, PLANE, "surface.normal"), &light_normal));
    CHECK(history_tests(with_mutant(shader, BRIDGE, DEPTH_TEST, "parameters.depthThreshold /= abs(dot(view, geometry_normal));"), &no_floor));
    // A spear: the middle pixel, its neighbours left and right 0.6 m lower and 10 % farther away: the light surface's normal.
    const auto spear = [&](const Shader& tested, double* off) {
      std::vector<std::array<float, 4>> thin = positions;
      for (const uint32_t x : {(WIDTH / 2) - 1, (WIDTH / 2) + 1}) {
        auto& beside = thin[(size_t{HEIGHT / 2} * WIDTH) + x];
        beside[1] -= 0.6f;
        beside[3] *= 1.1f;
      }
      sun[1] = {cameras[0][0], cameras[0][1], cameras[0][2], 1.f};
      fill(sun_texture.Get(), sun.data(), 16);
      fill(positions_texture.Get(), thin.data(), 16);
      std::vector<Float4> results;
      if (!execute() || !probe(tested, std::vector<Float4>{pixels[8], pixels[9]}, RECONSTRUCTED, &results)) return false;
      *off = std::abs((results[0][0] / (0.01 / std::cos(double{TILT}))) - 1.0);  // the camera stands over this pixel
      fill(positions_texture.Get(), positions.data(), 16);
      return execute();
    };
    double spear_off = 0.0;
    double spear_mutant = 0.0;
    CHECK(spear(shader, &spear_off));
    CHECK(spear(with_mutant(shader, BRIDGE, PLANE, "SurfaceNormalOf(at, float4(surface.position, surface.depth), neighbours)"), &spear_mutant));
    const bool part24 = tests.wrong == 0 && tests.wrong_rest == 0 && no_cosine.wrong > 0 && light_normal.wrong > 0 && no_floor.wrong > 0
                        && spear_off <= 2e-3 && spear_mutant > 1.0;
    std::printf("%s 24 the history's tests: %u of 27 depth thresholds off 0.01 over the view's cosine (%.3f to %.3f, %.4f to %.4f, %.5f to %.5f by camera), "
                "%u normal thresholds or lengths not 0.8 and %g; mutants: no cosine %u, the light surface's normal %u, no floor under the cosine %u (each must be > 0); a spear's threshold %.5f off "
                "(at most 0.002), mutant without the plane's test %.2f off (must be > 1)\n",
                part24 ? "PASS" : "FAIL", tests.wrong, cosines[0][0], cosines[0][1], cosines[1][0], cosines[1][1], cosines[2][0], cosines[2][1], tests.wrong_rest,
                HISTORY_FRAMES, no_cosine.wrong, light_normal.wrong, no_floor.wrong, spear_off, spear_mutant);
    failures += part24 ? 0 : 1;
  }

  // 25. Part 15's light and surfaces. This trace's scene: the floor, between the light and a surface under it. The last
  // trace's: a board 1.5 m up instead, between the light and a surface over the floor.
  {
    lights[0] = {0.f, 2.f, 0.f, 20.f};
    const std::array<std::array<float, 3>, 6> board = {{{0.12f, 1.5f, -1.f}, {0.4f, 1.5f, -1.f}, {0.4f, 1.5f, 1.f}, {0.12f, 1.5f, -1.f}, {0.4f, 1.5f, 1.f}, {0.12f, 1.5f, 1.f}}};
    Scene last_scene;
    CHECK(make_scene(board, &last_scene));
    last_scene_tlas = last_scene.tlas.Get();
    std::vector<Float4> surfaces;
    for (const float current : {1.f, -1.f}) {
      for (const float before : {1.f, -1.f}) {
        surfaces.push_back({0.3f, current, 0.2f, 0.f});
        surfaces.push_back({0.5f, before, 0.1f, 0.f});
      }
    }
    const auto seen_by = [&](const Shader& shader, uint32_t di_flags, std::array<float, 4>* seen) {
      std::vector<Float4> results;
      if (!probe(shader, surfaces, RECONSTRUCTED, &results, di_flags)) return false;
      for (size_t at = 0; at < seen->size(); ++at) (*seen)[at] = results[at][0];
      return true;
    };
    const Shader bias_ray = probe_shader({L"PROBE_LAST_SCENE", L"DI_CONSERVATIVE"});
    std::array<float, 4> last = {};
    std::array<float, 4> now = {};
    std::array<float, 4> wrong_scene = {};
    std::array<float, 4> wrong_surface = {};
    CHECK(seen_by(bias_ray, DI_LAST_SCENE, &last));
    CHECK(seen_by(bias_ray, 0, &now));
    CHECK(seen_by(with_mutant(bias_ray, SURFACE, "query.TraceRayInline(scene_previous,", "query.TraceRayInline(scene,"), DI_LAST_SCENE, &wrong_scene));
    CHECK(seen_by(with_mutant(bias_ray, BRIDGE, "DiVisible(last_place ? DiStart(previous, light_sample) : DiStart(DiMovedSurface(previous), light_sample),", "DiVisible(current.origin,"), DI_LAST_SCENE, &wrong_surface));
    // 29. The board over the last surface: solid (last_scene), or cloth, not opaque as the helper builds it.
    {
      std::array<std::array<float, 3>, 3> elsewhere = {{{100.f, -9.f, 0.f}, {101.f, -9.f, 0.f}, {100.f, -9.f, 1.f}}};
      Scene cloth_board;
      CHECK(make_scene(elsewhere, &cloth_board, board));
      const std::vector<Float4> under = {{0.3f, 2.f, 0.2f, 0.f}, {0.3f, 1.f, 0.1f, 0.f}};  // this trace's over the board, the last's under it
      const auto passes_board = [&](const Shader& shader, bool cloth, uint32_t di_flags, float* passed) {
        last_scene_tlas = (cloth ? cloth_board : last_scene).tlas.Get();
        std::vector<Float4> results;
        if (!probe(shader, under, RECONSTRUCTED, &results, di_flags)) return false;
        *passed = results[0][0];
        return true;
      };
      const Shader sun_ray = probe_shader({L"PROBE_LAST_SCENE", L"PROBE_SUN_RAY", L"DI_CONSERVATIVE"});
      std::array<float, 3> found = {};  // cloth, solid, this trace's scene (which has no board there)
      std::array<float, 3> planted = {};
      CHECK(passes_board(sun_ray, true, DI_LAST_SCENE, &found[0]));
      CHECK(passes_board(sun_ray, false, DI_LAST_SCENE, &found[1]));
      CHECK(passes_board(sun_ray, false, 0, &found[2]));
      CHECK(passes_board(with_mutant(sun_ray, L"rt_sun_light.hlsli", "RAY_FLAG_CULL_NON_OPAQUE) solid;", "RAY_FLAG_FORCE_OPAQUE) solid;"), true, DI_LAST_SCENE, &planted[0]));
      CHECK(passes_board(with_mutant(sun_ray, BRIDGE, "light_sample.direction, face, last_scene)", "light_sample.direction, face)"), false, DI_LAST_SCENE, &planted[1]));
      CHECK(passes_board(with_mutant(sun_ray, BRIDGE, "last_place ? previous.sun_origin : current.sun_origin", "current.sun_origin"), false, DI_LAST_SCENE, &planted[2]));
      const bool part29 = found == std::array{1.f, 0.f, 1.f} && planted == std::array{0.f, 1.f, 1.f};
      std::printf("%s 29 the sun's bias ray in the last trace's scene passes its cloth %g, its solid board %g, without the flag %g (1, 0, 1); mutants: cloth taken as "
                  "solid %g (0), this trace's scene %g, the current surface %g (1 each)\n",
                  part29 ? "PASS" : "FAIL", found[0], found[1], found[2], planted[0], planted[1], planted[2]);
      failures += part29 ? 0 : 1;
    }
    last_scene_tlas = nullptr;
    constexpr std::array<float, 4> IN_LAST = {0.f, 1.f, 0.f, 1.f};
    constexpr std::array<float, 4> IN_THIS = {1.f, 0.f, 1.f, 0.f};
    const bool part25 = last == IN_LAST && now == IN_THIS && wrong_scene != IN_LAST && wrong_surface != IN_LAST;
    std::printf("%s 25 the temporal bias ray's scene (surfaces as 15): with DI_LAST_SCENE %g, %g, %g, %g (the last trace's: 0, 1, 0, 1), without %g, %g, %g, %g (this "
                "trace's: 1, 0, 1, 0); mutants with the flag: this trace's scene %g, %g, %g, %g, the current surface %g, %g, %g, %g (neither 0, 1, 0, 1)\n",
                part25 ? "PASS" : "FAIL", last[0], last[1], last[2], last[3], now[0], now[1], now[2], now[3], wrong_scene[0], wrong_scene[1], wrong_scene[2],
                wrong_scene[3], wrong_surface[0], wrong_surface[1], wrong_surface[2], wrong_surface[3]);
    failures += part25 ? 0 : 1;
    // 37. The same rays with the eye STEP further back than at the last trace: this trace's places are the last trace's + STEP.
    {
      constexpr Float4 STEP = {3.f, 5.f, -2.f, 1.f};
      const auto from_here = [&](std::vector<Float4> places) {
        for (Float4& place : places) {
          for (size_t axis = 0; axis < 3; ++axis) place[axis] += STEP[axis];
        }
        return places;
      };
      const std::array<float, 4> kept = lights[0];
      keep_lights();  // the last trace's list holds it from that trace's eye
      for (size_t axis = 0; axis < 3; ++axis) lights[0][axis] += STEP[axis];
      last_scene_tlas = last_scene.tlas.Get();
      const std::vector<Float4> moved = from_here(surfaces);
      const std::vector<Float4> moved_sun = from_here({{0.3f, 2.f, 0.2f, 0.f}, {0.3f, 1.f, 0.1f, 0.f}});
      const std::vector<Float4> first_light = {{0.f, 0.f, 0.f, 0.f}, {}};  // light 0, its place
      const auto torch_ray = [&](const Shader& shader, std::array<float, 4>* seen) {
        std::vector<Float4> results;
        if (!probe(shader, moved, RECONSTRUCTED, &results, DI_LAST_SCENE, {}, STEP)) return false;
        for (size_t at = 0; at < seen->size(); ++at) (*seen)[at] = results[at][0];
        return true;
      };
      const auto one = [&](const Shader& shader, const std::vector<Float4>& asked, Float4* result) {
        std::vector<Float4> results;
        if (!probe(shader, asked, RECONSTRUCTED, &results, DI_LAST_SCENE, {}, STEP)) return false;
        *result = results[0];
        return true;
      };
      constexpr const char* START = "ray.Origin -= trace_step.xyz;";
      const Shader sun_ray = probe_shader({L"PROBE_LAST_SCENE", L"PROBE_SUN_RAY", L"DI_CONSERVATIVE"});
      const Shader last_light = probe_shader({L"PROBE_LAST_LIGHT"});
      std::array<std::array<float, 4>, 3> torch = {};  // the shipped text, no step, the wrong way
      std::array<Float4, 3> sun_seen = {};
      std::array<Float4, 2> light = {};
      CHECK(torch_ray(bias_ray, &torch[0]));
      CHECK(torch_ray(with_mutant(bias_ray, SURFACE, START, "ray.Origin -= 0.f;"), &torch[1]));
      CHECK(torch_ray(with_mutant(bias_ray, SURFACE, START, "ray.Origin += trace_step.xyz;"), &torch[2]));
      CHECK(one(sun_ray, moved_sun, &sun_seen[0]));
      CHECK(one(with_mutant(sun_ray, L"rt_sun_light.hlsli", START, "ray.Origin -= 0.f;"), moved_sun, &sun_seen[1]));
      CHECK(one(with_mutant(sun_ray, L"rt_sun_light.hlsli", START, "ray.Origin += trace_step.xyz;"), moved_sun, &sun_seen[2]));
      CHECK(one(last_light, first_light, &light[0]));
      CHECK(one(with_mutant(last_light, SURFACE, "light.place.xyz += trace_step.xyz;", "light.place.xyz -= trace_step.xyz;"), first_light, &light[1]));
      const std::array<float, 4> here = lights[0];
      const bool part35 = torch[0] == IN_LAST && torch[1] != IN_LAST && torch[2] != IN_LAST && sun_seen[0][0] == 0.f && sun_seen[1][0] == 1.f
                          && sun_seen[2][0] == 1.f && std::equal(here.begin(), here.begin() + 3, light[0].begin())
                          && !std::equal(here.begin(), here.begin() + 3, light[1].begin());
      std::printf("%s 37 another eye than the last trace's: the bias ray %g, %g, %g, %g (0, 1, 0, 1), the sun's %g (0), the kept light at %g, %g, %g (%g, %g, %g); "
                  "mutants: no step %g, %g, %g, %g, the wrong way %g, %g, %g, %g (neither 0, 1, 0, 1), the sun's %g, %g (1, 1), the light's x %g\n",
                  part35 ? "PASS" : "FAIL", torch[0][0], torch[0][1], torch[0][2], torch[0][3], sun_seen[0][0], light[0][0], light[0][1], light[0][2], here[0],
                  here[1], here[2], torch[1][0], torch[1][1], torch[1][2], torch[1][3], torch[2][0], torch[2][1], torch[2][2], torch[2][3], sun_seen[1][0],
                  sun_seen[2][0], light[1][0]);
      failures += part35 ? 0 : 1;
      lights[0] = kept;
      last_scene_tlas = nullptr;
    }
  }

  // 38. The torches' own motion (DiMotion) between two cameras: each picture's jitter in its camera's rows, then beside them, as Attila's is.
  {
    using Row = std::array<double, 4>;
    using View = std::array<Row, 3>;  // clip x, y and w of a place, without a jitter
    constexpr double UP = 1.7;        // 1 over the tangent of half the view's height
    constexpr double ACROSS = UP * HEIGHT / WIDTH;
    constexpr std::array<double, 2> JITTER = {0.31, -0.42};  // this picture's, pixels, x right, y down
    constexpr std::array<double, 2> LAST_JITTER = {-0.27, 0.36};
    const auto view_from = [](const std::array<double, 3>& eye, double yaw, double pitch) {
      const std::array<double, 3> ahead = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
      const std::array<double, 3> right = {std::cos(yaw), 0.0, -std::sin(yaw)};
      const std::array<double, 3> up = {(ahead[1] * right[2]) - (ahead[2] * right[1]), (ahead[2] * right[0]) - (ahead[0] * right[2]),
                                        (ahead[0] * right[1]) - (ahead[1] * right[0])};
      const auto row = [&eye](const std::array<double, 3>& axis, double scale) {
        return Row{axis[0] * scale, axis[1] * scale, axis[2] * scale, -scale * ((axis[0] * eye[0]) + (axis[1] * eye[1]) + (axis[2] * eye[2]))};
      };
      return View{row(right, ACROSS), row(up, UP), row(ahead, 1.0)};
    };
    const auto rows_of = [](const View& view, const std::array<double, 2>& jitter) {
      std::array<Float4, 4> rows = {};
      for (size_t at = 0; at < 4; ++at) {
        rows[0][at] = static_cast<float>(view[0][at] + (2.0 * jitter[0] / WIDTH * view[2][at]));
        rows[1][at] = static_cast<float>(view[1][at] - (2.0 * jitter[1] / HEIGHT * view[2][at]));
        rows[2][at] = rows[3][at] = static_cast<float>(view[2][at]);
      }
      return rows;
    };
    // Where a view has a place without its jitter: pixels, and its depth.
    const auto seen_in = [](const View& view, const Float4& place) {
      std::array<double, 3> clip = {};
      for (size_t axis = 0; axis < 3; ++axis) {
        clip[axis] = (view[axis][0] * place[0]) + (view[axis][1] * place[1]) + (view[axis][2] * place[2]) + view[axis][3];
      }
      return std::array<double, 3>{((clip[0] / clip[2] * 0.5) + 0.5) * WIDTH, (0.5 - (clip[1] / clip[2] * 0.5)) * HEIGHT, clip[2]};
    };
    const View view = view_from({0.0, 0.0, 0.0}, 0.6, -0.2);
    const View last_view = view_from({-0.35, 0.12, 0.8}, 0.63, -0.21);
    std::vector<Float4> places;
    for (const double depth : {0.3, 4.0, 9.0, 60.0, 400.0}) {  // the nearest lie behind the last camera
      for (const double y : {-0.95, -0.4, 0.1, 0.9}) {
        for (const double x : {-0.95, -0.3, 0.2, 0.95}) {
          Float4 place = {};
          for (size_t axis = 0; axis < 3; ++axis) {
            place[axis] = static_cast<float>(depth * (view[2][axis] + (view[0][axis] * x / (ACROSS * ACROSS)) + (view[1][axis] * y / (UP * UP))));
          }
          places.push_back(place);
          places.push_back({static_cast<float>(places.size() / 2), 0.f, 0.f, 0.f});  // its pixel
        }
      }
    }
    struct Off {
      uint32_t wrong = 0;   // places over 0.01 pixels or 2 mm off
      uint32_t behind = 0;  // the last camera: no motion
      double most = 0.0;    // pixels
    };
    const auto judge = [&](const Shader& shader, bool beside, Off* off) {
      const std::array<double, 2> none = {};
      const std::array<Float4, 4> rows = rows_of(view, beside ? none : JITTER);
      const std::array<Float4, 4> last_rows = rows_of(last_view, beside ? none : LAST_JITTER);
      Float4 words = {};
      if (beside) words = {static_cast<float>(JITTER[0]), static_cast<float>(JITTER[1]), static_cast<float>(LAST_JITTER[0]), static_cast<float>(LAST_JITTER[1])};
      std::vector<Float4> results;
      if (!probe(shader, places, RECONSTRUCTED, &results, 0, rows, {}, last_rows, words)) return false;
      for (size_t at = 0; at < results.size(); ++at) {
        const std::array<double, 3> now = seen_in(view, places[at * 2]);
        const std::array<double, 3> before = seen_in(last_view, places[at * 2]);
        const bool behind = before[2] <= 0.0;
        const double pixels = behind ? std::hypot(results[at][0], results[at][1]) : std::hypot(results[at][0] - (before[0] - now[0]), results[at][1] - (before[1] - now[1]));
        const double metres = std::abs(results[at][2] - (behind ? 0.0 : before[2] - now[2]));
        off->wrong += (pixels <= 0.01 && metres <= 0.002) ? 0 : 1;  // (a NaN is wrong)
        off->behind += behind ? 1 : 0;
        off->most = std::max(off->most, pixels);
      }
      return true;
    };
    const Shader motion = probe_shader({L"PROBE_MOTION"});
    constexpr const char* NOW = "- UnshearedScreen(surface.position, view_projection);";
    std::array<Off, 2> shipped_off = {};  // the jitter in the rows, beside them
    std::array<Off, 4> planted = {};
    CHECK(judge(motion, false, &shipped_off[0]));
    CHECK(judge(motion, true, &shipped_off[1]));
    CHECK(judge(with_mutant(motion, BRIDGE, NOW, "- UnshearedScreen(surface.position, view_projection) - jitter_words.xy;"), true, &planted[0]));
    CHECK(judge(with_mutant(motion, L"rt_camera.hlsli", "(dot(registers[0].xyz, forward) / dot(forward, forward)) * registers[3]", "0.f * registers[3]"), false, &planted[1]));
    CHECK(judge(with_mutant(motion, BRIDGE, "UnshearedScreen(surface.position, previous_view_projection) - UnshearedScreen(surface.position, view_projection)",
                            "UnshearedScreen(surface.position, view_projection) - UnshearedScreen(surface.position, previous_view_projection)"),
                true, &planted[2]));
    CHECK(judge(with_mutant(motion, BRIDGE, "last_depth - surface.view_depth", "0.f"), true, &planted[3]));
    const uint32_t asked = static_cast<uint32_t>(places.size() / 2);
    const uint32_t before_it = asked - shipped_off[0].behind;
    const bool part38 = shipped_off[0].wrong == 0 && shipped_off[1].wrong == 0 && shipped_off[0].behind > 0
                        && std::ranges::all_of(planted, [&](const Off& off) { return off.wrong == before_it; });
    std::printf("%s 38 the torches' motion at %u places (%u behind the last camera: none): %u off with the jitter in the rows (at most %.4f px), %u with it beside them (%.4f px); "
                "0.01 px and 2 mm allowed; mutants: the picture's jitter kept %u, the rows' kept %u, turned round %u, no change of depth %u (%u each)\n",
                part38 ? "PASS" : "FAIL", asked, shipped_off[0].behind, shipped_off[0].wrong, shipped_off[0].most, shipped_off[1].wrong, shipped_off[1].most,
                planted[0].wrong, planted[1].wrong, planted[2].wrong, planted[3].wrong, before_it);
    failures += part38 ? 0 : 1;

    // The game's motion beside the camera's: a third of the places each stand still, came a metre nearer, and stood behind the last camera;
    // and the same with a motion of two channels, whose change of depth is the camera's.
    constexpr std::array<double, 2> GAMES = {3.25, -7.5};
    std::vector<Float4> texels(size_t{WIDTH} * HEIGHT);
    for (size_t at = 0; at < asked; ++at) {
      const double depth = seen_in(view, places[at * 2])[2];
      const double camera_change = seen_in(last_view, places[at * 2])[2] - depth;
      texels[at] = {static_cast<float>(GAMES[0]), static_cast<float>(GAMES[1]), static_cast<float>(std::array{camera_change, camera_change + 1.0, -2.0 * depth}[at % 3]), 0.f};
    }
    const ComPtr<ID3D12Resource> motion_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    fill(motion_texture.Get(), texels.data(), sizeof(Float4));
    CHECK(execute());
    const auto games_off = [&](const Shader& shader, bool with_depth, uint32_t* off) {
      using namespace twattila::dlaa_helper;
      const std::array<Float4, 4> rows = rows_of(view, JITTER);
      const std::array<Float4, 4> last_rows = rows_of(last_view, LAST_JITTER);
      std::vector<Float4> results;
      if (!probe(shader, places, RECONSTRUCTED, &results, DI_OBJECT_MOTION | (with_depth ? DI_OBJECT_DEPTH : 0u), rows, {}, last_rows, {}, {}, {}, motion_texture.Get())) return false;
      *off = 0;
      for (size_t at = 0; at < results.size(); ++at) {
        const double depth = seen_in(view, places[at * 2])[2];
        const double change = with_depth ? texels[at][2] : (seen_in(last_view, places[at * 2])[2] - depth);
        const std::array<double, 3> right = (depth + change > 0.0) ? std::array{GAMES[0], GAMES[1], change} : std::array<double, 3>{};
        const bool same = std::abs(results[at][0] - right[0]) < 1e-4 && std::abs(results[at][1] - right[1]) < 1e-4 && std::abs(results[at][2] - right[2]) < 2e-3;
        *off += same ? 0 : 1;
      }
      return true;
    };
    std::array<uint32_t, 4> games = {};
    CHECK(games_off(motion, true, &games[0]));
    CHECK(games_off(motion, false, &games[1]));
    CHECK(games_off(with_mutant(motion, BRIDGE, "((di_flags & DI_OBJECT_DEPTH) != 0u) ? (surface.view_depth + shared_motion.z) : ", ""), true, &games[2]));
    CHECK(games_off(with_mutant(motion, BRIDGE, "? shared_motion.xy", "? 0.f * shared_motion.xy"), true, &games[3]));
    const bool part38_games = games[0] == 0 && games[1] == 0 && games[2] * 3 >= asked && games[3] * 3 >= asked;
    std::printf("%s 38b the game's motion: %u of %u off, %u with two channels; mutants: its change of depth left out %u, its way across the picture %u (a third at least)\n",
                part38_games ? "PASS" : "FAIL", games[0], asked, games[1], games[2], games[3]);
    failures += part38_games ? 0 : 1;
  }

  // 31-34 (their own floor, lights and scenes; every constant and texture back at their end). The camera 20 m over the picture's middle,
  // its pixels 1.2 cm apart on the floor, `step` (metres) further along x than at the last trace.
  {
    constexpr float APART = 0.012f;
    constexpr float EYE_HEIGHT = 20.f;
    constexpr uint32_t LIGHT_IMPORTANCE = 16384;
    constexpr uint32_t LIGHT_HISTORY = 131072;
    constexpr uint32_t PARITY = 32768;
    const float across_view = 2.f * EYE_HEIGHT / (WIDTH * APART);
    const float down_view = 2.f * EYE_HEIGHT / (HEIGHT * APART);
    const auto set_view = [&](Pass* pass, uint32_t path_flags, float step) {
      std::array<float, 16> rows = {across_view, 0.f, 0.f, 0.f, 0.f, 0.f, -down_view, 0.f, 0.f, -1.f, 0.f, EYE_HEIGHT - 0.1f, 0.f, -1.f, 0.f, EYE_HEIGHT};
      set_bytes(pass, "Paths", "view_projection", rows.data(), sizeof(rows));
      rows[3] = across_view * step;  // this frame's places are `step` nearer the last camera's right
      set_bytes(pass, "Paths", "previous_view_projection", rows.data(), sizeof(rows));
      set_uint(pass, "Paths", "path_flags", path_flags);
      const Float4 moved = {-step, 0.f, 0.f, 1.f};
      set_bytes(pass, "Paths", "trace_step", moved.data(), sizeof(moved));
    };
    // The place a pixel shows of a surface `height` over the floor there.
    const auto shown = [&](uint32_t x, uint32_t y, float height) {
      const float nearer = 1.f - (height / EYE_HEIGHT);
      const Float4 at = {(static_cast<float>(x) + 0.5f - (WIDTH / 2)) * APART * nearer, height, (static_cast<float>(y) + 0.5f - (HEIGHT / 2)) * APART * nearer, 0.f};
      return Float4{at[0], at[1], at[2], std::hypot(at[0], EYE_HEIGHT - height, at[2])};
    };
    sun[1] = {0.f, EYE_HEIGHT, 0.f, 1.f};
    fill(sun_texture.Get(), sun.data(), 16);
    light_size = 0.f;
    kinds = {};
    const auto wall_at = [](float x) {
      const std::array<std::array<float, 3>, 4> corners = {{{x, -1.f, -4.f}, {x, -1.f, 4.f}, {x, 3.f, 4.f}, {x, 3.f, -4.f}}};
      return std::vector<std::array<float, 3>>{corners[0], corners[1], corners[2], corners[0], corners[2], corners[3]};
    };
    // Whether the wall (at `wall_x`) stands between `place` and `lamp`; 0 or 1, or 2 within 5 cm of its rim.
    const auto behind_wall = [](const Float4& place, const std::array<float, 4>& lamp, float wall_x) {
      if ((place[0] < wall_x) == (lamp[0] < wall_x)) return (std::abs(place[0] - wall_x) < 0.05f) ? 2 : 0;
      const float share = (wall_x - place[0]) / (lamp[0] - place[0]);
      const float over = std::min({std::lerp(place[1], lamp[1], share) + 1.f, 3.f - std::lerp(place[1], lamp[1], share), 4.f - std::abs(std::lerp(place[2], lamp[2], share))});
      return (std::abs(over) < 0.05f || std::abs(place[0] - wall_x) < 0.05f) ? 2 : (over > 0.f ? 1 : 0);
    };
    const auto away = [](const std::array<float, 4>& lamp, const Float4& at) {
      return std::sqrt(((lamp[0] - at[0]) * (lamp[0] - at[0])) + ((lamp[1] - at[1]) * (lamp[1] - at[1])) + ((lamp[2] - at[2]) * (lamp[2] - at[2])));
    };
    constexpr const wchar_t* TORCH_BITS = L"rt_lights.cs_6_5.hlsl";
    const Shader bits_shader = {.file = TORCH_BITS, .defines = {}};
    const std::vector<uint32_t> unwritten(size_t{WIDTH} * MASK_ROWS, 0u);
    // The bit of `lamp` in a pixel's word by its tile's list; one a list with room leaves out is lit in the game (1); -1: left out of a
    // full list.
    const auto bit_of = [&](const std::vector<uint32_t>& words, uint32_t x, uint32_t y, uint32_t lamp) {
      for (uint32_t slot = 0; slot < 32; ++slot) {
        const uint32_t word = words[(size_t{HEIGHT + ((y / TILE) * 2) + (slot >> 4)} * WIDTH) + ((x / TILE) * 4) + ((slot >> 2) & 3)];
        const uint32_t listed = (word >> ((slot & 3) * 8)) & 0xFFu;
        if (listed == lamp) return static_cast<int>((words[(size_t{y} * WIDTH) + x] >> slot) & 1u);
        if (listed == 0xFFu) return 1;
      }
      return -1;
    };
    const auto bits_read = [&] {
      const std::vector<uint8_t> bytes = read_texture(mask_texture.Get(), 4);
      std::vector<uint32_t> words(bytes.size() / 4);
      std::memcpy(words.data(), bytes.data(), bytes.size());
      return words;
    };

    // 31. The torches' own bits (rt_lights), every reached torch asked: 100 torches, half of them under the floor, a wall on it. Right of
    // x = 12 m the picture shows a flat surface the scene does not have (a blade of grass, which no torch's ray meets).
    {
      constexpr uint32_t TORCHES = 100;
      constexpr float FLOOR_END = 12.f;
      constexpr float WALL = 3.f;
      std::vector<std::array<float, 3>> solid = wall_at(WALL);
      const std::array<std::array<float, 3>, 4> ground = {{{-60.f, 0.f, -60.f}, {FLOOR_END, 0.f, -60.f}, {FLOOR_END, 0.f, 60.f}, {-60.f, 0.f, 60.f}}};
      for (const size_t corner : {0, 1, 2, 0, 2, 3}) solid.push_back(ground[corner]);
      Scene cellar;
      CHECK(make_scene(solid, &cellar));
      scene_tlas = cellar.tlas.Get();
      std::mt19937 draw(2904);
      std::uniform_real_distribution<float> unit(0.f, 1.f);
      for (uint32_t torch = 0; torch < TORCHES; ++torch) {
        lights[torch] = {-24.f + (48.f * unit(draw)), ((torch & 1) != 0) ? 0.5f + (2.f * unit(draw)) : -0.5f - (2.f * unit(draw)), -14.f + (28.f * unit(draw)), 4.f + (16.f * unit(draw))};
      }
      std::vector<Float4> flat(size_t{WIDTH} * HEIGHT);
      for (size_t pixel = 0; pixel < flat.size(); ++pixel) flat[pixel] = shown(static_cast<uint32_t>(pixel % WIDTH), static_cast<uint32_t>(pixel / WIDTH), 0.f);
      fill(positions_texture.Get(), flat.data(), 16);
      CHECK(execute());
      struct Bits {
        size_t under = 0, under_wrong = 0;  // torches under the floor, whose ray meets it: dark
        size_t open = 0, open_wrong = 0;    // the same where nothing stands between: lit
        size_t over = 0, over_wrong = 0;    // torches over it: the wall's shadow
        size_t tiles = 0, lists_wrong = 0;  // tiles whose list is not its torches over the plane, then those under it
        size_t full = 0;                    // tiles that reach over 32
      };
      const auto judge = [&](const Shader& shader, Bits* found) {
        Pass pass;
        if (!make_pass(shader, &pass)) return false;
        bind_pass(&pass, di_bound());
        light_total = TORCHES;
        set_constants(&pass, 1, 0, 0);
        set_view(&pass, 0, 0.f);
        fill(mask_texture.Get(), unwritten.data(), 4);
        const bool ran = execute() && dispatch(&pass);
        light_total = LIGHTS;
        if (!ran) return false;
        const std::vector<uint32_t> words = bits_read();
        for (uint32_t tile = 0; tile < TILES_X * TILES_Y; ++tile) {
          const uint32_t left = (tile % TILES_X) * TILE;
          const uint32_t top = (tile / TILES_X) * TILE;
          std::array<uint32_t, TORCHES> list = {};
          uint32_t listed_over = 0;
          uint32_t listed_all = 0;
          bool certain = true;
          for (const bool over : {true, false}) {
            for (uint32_t torch = 0; torch < TORCHES; ++torch) {
              if ((lights[torch][1] > 0.f) != over) continue;
              float nearest = 1e9f;
              for (uint32_t pixel = 0; pixel < TILE * TILE; ++pixel) {
                const Float4& at = flat[(size_t{top + (pixel / TILE)} * WIDTH) + left + (pixel % TILE)];
                nearest = std::min(nearest, away(lights[torch], at));
              }
              certain = certain && std::abs(nearest - lights[torch][3]) > 0.02f;
              if (nearest < lights[torch][3]) list[listed_all++] = torch;
            }
            if (over) listed_over = listed_all;
          }
          if (!certain) continue;
          ++found->tiles;
          found->full += (listed_all > 32 && listed_over > 0 && listed_over < listed_all) ? 1 : 0;
          bool same = true;
          for (uint32_t slot = 0; slot < 32; ++slot) {
            const uint32_t word = words[(size_t{HEIGHT + ((tile / TILES_X) * 2) + (slot >> 4)} * WIDTH) + ((tile % TILES_X) * 4) + ((slot >> 2) & 3)];
            const uint32_t expected = (slot < listed_all) ? list[slot] : 0xFFu;
            same = same && ((word >> ((slot & 3) * 8)) & 0xFFu) == expected;
          }
          found->lists_wrong += same ? 0 : 1;
        }
        for (uint32_t y = 3; y < HEIGHT; y += 7) {
          for (uint32_t x = 3; x < WIDTH; x += 7) {
            const Float4& at = flat[(size_t{y} * WIDTH) + x];
            const float lifted = 0.0029994224f + (at[3] * 0.001f);  // rt_scene.hlsli SurfaceOffset: where the ray starts over the plane
            for (uint32_t torch = 0; torch < TORCHES; ++torch) {
              const float distance = away(lights[torch], at);
              const int walled = behind_wall(at, lights[torch], WALL);
              const int bit = bit_of(words, x, y, torch);
              if (bit < 0 || walled == 2 || distance > lights[torch][3] - 0.02f) continue;
              const float floor_met = at[0] + ((lights[torch][0] - at[0]) * lifted / (lifted - lights[torch][1]));
              if (lights[torch][1] > 0.f) {
                ++found->over;
                found->over_wrong += (bit == 1 - walled) ? 0 : 1;
              } else if (std::abs(floor_met - FLOOR_END) < 0.05f) {
                continue;
              } else if (floor_met < FLOOR_END) {
                ++found->under;
                found->under_wrong += (bit == 0) ? 0 : 1;
              } else {
                ++found->open;
                found->open_wrong += (bit == 1 - walled) ? 0 : 1;
              }
            }
          }
        }
        return true;
      };
      Bits now;
      Bits not_asked;
      Bits one_order;
      CHECK(judge(bits_shader, &now));
      CHECK(judge(with_mutant(bits_shader, L"rt_lights_pixel.hlsli", "reached = WithBit(reached, light);", "if (!planar || dot(to_light, normal) > 0.f) reached = WithBit(reached, light);"), &not_asked));
      CHECK(judge(with_mutant(bits_shader, L"rt_lights_pixel.hlsli", "front = WithBit(front, light);", "front = reached;"), &one_order));
      const bool part31 = now.under > 100000 && now.under_wrong == 0 && now.open > 100000 && now.open_wrong == 0 && now.over > 100000 && now.over_wrong == 0
                          && now.tiles > 10000 && now.lists_wrong == 0 && now.full > 1000 && not_asked.under_wrong > 0 && one_order.lists_wrong > 0;
      const auto told = [](const Bits& found) {
        return std::format("{} of {} bits of torches under the floor lit, {} of {} with nothing between wrong, {} of {} of torches over it wrong, {} of {} lists wrong",
                           found.under_wrong, found.under, found.open_wrong, found.open, found.over_wrong, found.over, found.lists_wrong, found.tiles);
      };
      std::printf("%s 31 the torches' bits: %s (0 each; %zu tiles reach over 32)\n   mutant (none asked behind a flat pixel's plane, as before): %s\n   mutant (one order for all): %s\n",
                  part31 ? "PASS" : "FAIL", told(now).c_str(), now.full, told(not_asked).c_str(), told(one_order).c_str());
      failures += part31 ? 0 : 1;
    }

    // 32. Importance-Sampled Torch Shadows: six torches and ridges across the picture, 12 pixels each, which no ray meets. The wall
    // is put up after the first trace; 64 traces later every torch at a pixel on a ridge's or a valley's line, or behind its pixel's
    // own face, must have its shadow; still, and with the camera 12 pixels further each frame.
    {
      constexpr uint32_t RIDGE = 12;
      constexpr uint32_t TORCHES = 6;
      constexpr uint32_t TRACES = 64;
      constexpr float SLOPE = 0.3f;
      std::vector<Float4> ridges(size_t{WIDTH} * HEIGHT);
      for (size_t pixel = 0; pixel < ridges.size(); ++pixel) {
        const uint32_t x = static_cast<uint32_t>(pixel % WIDTH);
        const uint32_t phase = x % RIDGE;
        ridges[pixel] = shown(x, static_cast<uint32_t>(pixel / WIDTH), SLOPE * APART * static_cast<float>(std::min(phase, RIDGE - phase)));
      }
      fill(positions_texture.Get(), ridges.data(), 16);
      fill(last_positions_texture.Get(), ridges.data(), 16);
      CHECK(execute());
      constexpr std::array<std::array<float, 4>, TORCHES> PLACES = {{{14.f, 1.2f, -3.f, 60.f}, {17.f, 1.5f, 2.f, 60.f}, {12.f, 1.f, 5.f, 60.f}, {-13.f, 1.4f, 1.f, 60.f}, {16.f, 1.1f, -1.f, 60.f}, {13.f, -1.5f, 0.f, 60.f}}};
      struct Kept {
        size_t uncertain = 0, uncertain_wrong = 0;  // at a line, or behind the pixel's face
        size_t faced = 0, faced_wrong = 0;          // before it (its few rays go by its light there: told)
        size_t first_wrong = 0;                     // after the first trace, which asks for every torch
      };
      const auto judge = [&](const Shader& shader, float step, Kept* found) {
        Pass pass;
        if (!make_pass(shader, &pass)) return false;
        scene_tlas = floor_scene.tlas.Get();
        bind_pass(&pass, di_bound());
        light_total = TORCHES;
        Scene wall;
        float wall_x = 0.f;
        std::array<std::array<float, 4>, TORCHES> now = {};
        bool ran = true;
        const auto count = [&](size_t* line, size_t* line_wrong, size_t* face, size_t* face_wrong, bool wall_there) {
          const std::vector<uint32_t> words = bits_read();
          for (uint32_t y = 5; y < HEIGHT; y += 11) {
            for (uint32_t x = 1; x < WIDTH; ++x) {
              const uint32_t phase = x % RIDGE;
              const Float4& at = ridges[(size_t{y} * WIDTH) + x];
              for (uint32_t torch = 0; torch < TORCHES; ++torch) {
                const int walled = wall_there ? behind_wall(at, now[torch], wall_x) : 0;
                if (walled == 2) continue;
                const bool wrong = bit_of(words, x, y, torch) != 1 - walled;
                // The rising face's normal is (-SLOPE, 1, 0), the falling one's (SLOPE, 1, 0), each times one number.
                const float face_x = (phase < RIDGE / 2) ? -SLOPE : SLOPE;
                const bool behind = (face_x * (now[torch][0] - at[0])) + (now[torch][1] - at[1]) < 0.f;
                const bool on_line = phase == 0 || phase == RIDGE / 2;
                ++*((on_line || behind) ? line : face);
                *((on_line || behind) ? line_wrong : face_wrong) += wrong ? 1 : 0;
              }
            }
          }
        };
        for (uint32_t trace = 0; ran && trace <= TRACES; ++trace) {
          for (uint32_t torch = 0; torch < TORCHES; ++torch) {
            now[torch] = PLACES[torch];
            now[torch][0] += step * (static_cast<float>(TRACES / 2) - static_cast<float>(trace));
            lights[torch] = now[torch];
          }
          wall_x = step * (static_cast<float>(TRACES / 2) - static_cast<float>(trace));
          if (trace > 0) {
            if (trace == 1 || step != 0.f) ran = make_scene(wall_at(wall_x), &wall);
          } else {
            const std::array<std::array<float, 3>, 3> far_away = {{{0.f, -500.f, 0.f}, {1.f, -500.f, 0.f}, {0.f, -500.f, 1.f}}};
            ran = make_scene(far_away, &wall);
          }
          scene_tlas = wall.tlas.Get();
          bind_pass(&pass, di_bound());
          previous.fill(0xFFFFFFFFu);
          previous[0] = 0x03020100u;
          previous[1] = 0xFFFF0504u;
          set_constants(&pass, trace + 1, 0, LIGHT_IMPORTANCE);
          set_view(&pass, ((trace > 0) ? LIGHT_HISTORY : 0u) | (((trace & 1) != 0) ? PARITY : 0u), step);
          ran = ran && dispatch(&pass);
          if (ran && trace == 0) {
            Kept first;
            count(&first.uncertain, &first.uncertain_wrong, &first.faced, &first.faced_wrong, false);
            found->first_wrong = first.uncertain_wrong + first.faced_wrong;
          }
        }
        if (ran) count(&found->uncertain, &found->uncertain_wrong, &found->faced, &found->faced_wrong, true);
        previous.fill(0xFFFFFFFFu);
        light_total = LIGHTS;
        scene_tlas = floor_scene.tlas.Get();
        return ran;
      };
      bool part32 = true;
      std::string lines;
      for (const float step : {0.f, static_cast<float>(RIDGE) * APART}) {
        Kept now;
        Kept by_angle;
        CHECK(judge(bits_shader, step, &now));
        CHECK(judge(with_mutant(bits_shader, L"rt_lights.hlsli", "(planar && dot(to_light, normal) > 0.f) ? normal : normalize(to_light)", "normal"), step, &by_angle));
        const auto share = [](size_t wrong, size_t all) { return 100.0 * static_cast<double>(wrong) / static_cast<double>(all); };
        part32 = part32 && now.first_wrong == 0 && now.uncertain > 100000 && share(now.uncertain_wrong, now.uncertain) <= 0.1 && share(by_angle.uncertain_wrong, by_angle.uncertain) > 1.0;
        lines += std::format("\n   {}: {:.4f} % of {} bits at lines or behind the face still the old ones (at most 0.1), {:.3f} % of {} before it; mutant (weighed by the pixel's normal, as before): "
                             "{:.3f} % (over 1) and {:.3f} %; {} wrong after the first trace (0)",
                             (step == 0.f) ? "still" : "12 pixels a frame", share(now.uncertain_wrong, now.uncertain), now.uncertain, share(now.faced_wrong, now.faced), now.faced,
                             share(by_angle.uncertain_wrong, by_angle.uncertain), share(by_angle.faced_wrong, by_angle.faced), now.first_wrong);
      }
      std::printf("%s 32 the picked torches' kept bits, 64 traces after a wall is put up:%s\n", part32 ? "PASS" : "FAIL", lines.c_str());
      failures += part32 ? 0 : 1;
    }

    // 37. Importance-Sampled Torch Shadows' ray to a light for its shadow alone, over a flat floor.
    {
      constexpr uint32_t TORCHES = 4;
      constexpr uint32_t SPOT = 3;
      constexpr uint32_t TRACES = 64;
      constexpr float BRIGHTNESS = 0.5f;
      std::vector<Float4> flat(size_t{WIDTH} * HEIGHT);
      for (size_t pixel = 0; pixel < flat.size(); ++pixel) flat[pixel] = shown(static_cast<uint32_t>(pixel % WIDTH), static_cast<uint32_t>(pixel / WIDTH), 0.f);
      fill(positions_texture.Get(), flat.data(), 16);
      fill(last_positions_texture.Get(), flat.data(), 16);
      CHECK(execute());
      const auto kept_colours = colours;
      const auto kept_kinds = kinds;
      lights[0] = {14.f, 1.2f, -3.f, 60.f};
      lights[1] = {17.f, 1.5f, 2.f, 60.f};
      lights[2] = {12.f, 1.f, 5.f, 60.f};  // as the other two beyond the wall: each judged pixel gives the spot light a ray in a fifth of the frames
      lights[SPOT] = {16.f, 1.1f, -1.f, 60.f};
      struct Followed {
        size_t first_wrong = 0;             // after the first trace, which asks for every light
        size_t changed = 0, stale = 0;      // the spot light's bits that the wall changed, and those still the old ones
        std::vector<uint32_t> last_words;
      };
      const auto judge = [&](const Shader& shader, bool wall_goes, Followed* found) {
        Pass pass;
        if (!make_pass(shader, &pass)) return false;
        const std::array<std::array<float, 3>, 3> far_away = {{{0.f, -500.f, 0.f}, {1.f, -500.f, 0.f}, {0.f, -500.f, 1.f}}};
        Scene walled;
        Scene open;
        if (!make_scene(wall_at(0.f), &walled) || !make_scene(far_away, &open)) return false;
        light_total = TORCHES;
        previous.fill(0xFFFFFFFFu);
        previous[0] = 0x03020100u;
        const auto count = [&](bool wall_there, bool last) {
          const std::vector<uint32_t> words = bits_read();
          for (uint32_t y = 5; y < HEIGHT; y += 11) {
            for (uint32_t x = 1; x < WIDTH; ++x) {
              const int behind = behind_wall(flat[(size_t{y} * WIDTH) + x], lights[SPOT], 0.f);
              if (behind == 2) continue;
              const bool wrong = bit_of(words, x, y, SPOT) != 1 - (wall_there ? behind : 0);
              if (!last) {
                found->first_wrong += wrong ? 1 : 0;
              } else if (behind == 1) {
                ++found->changed;
                found->stale += wrong ? 1 : 0;
              }
            }
          }
          if (last) found->last_words = words;
        };
        bool ran = true;
        for (uint32_t trace = 0; ran && trace <= TRACES; ++trace) {
          const bool wall_there = (trace == 0) == wall_goes;
          scene_tlas = (wall_there ? walled : open).tlas.Get();
          bind_pass(&pass, di_bound());
          set_constants(&pass, trace + 1, 0, LIGHT_IMPORTANCE);
          set_view(&pass, ((trace > 0) ? LIGHT_HISTORY : 0u) | (((trace & 1) != 0) ? PARITY : 0u), 0.f);
          ran = dispatch(&pass);
          if (ran && (trace == 0 || trace == TRACES)) count(wall_there, trace != 0);
        }
        previous.fill(0xFFFFFFFFu);
        light_total = LIGHTS;
        scene_tlas = floor_scene.tlas.Get();
        return ran;
      };
      const auto send = [&](bool shadow_only, bool told) {
        colours.fill({1.f, 1.f, 1.f, 0.f});
        if (shadow_only) colours[SPOT] = {0.f, 0.f, 0.f, BRIGHTNESS};
        kinds = {};
        if (told) kinds[0] = uint32_t{twattila::dlaa_bridge::RT_LIGHT_SHADOW_ONLY} << (SPOT * 8);
      };
      const auto share = [](const Followed& found) { return 100.0 * static_cast<double>(found.stale) / static_cast<double>(std::max<size_t>(found.changed, 1)); };
      bool part37 = true;
      std::string lines;
      for (const bool wall_goes : {true, false}) {
        Followed now;
        Followed untold;
        Followed unread;
        send(true, true);
        CHECK(judge(bits_shader, wall_goes, &now));
        CHECK(judge(with_mutant(bits_shader, L"rt_lights.hlsli", "light_colours[light].www", "light_colours[light].rgb"), wall_goes, &unread));
        send(true, false);
        CHECK(judge(bits_shader, wall_goes, &untold));
        part37 = part37 && now.first_wrong == 0 && now.changed > 10000 && share(now) <= 0.1 && share(untold) > 99.0 && share(unread) > 99.0;
        lines += std::format("\n   {}: {:.4f} % of {} bits still the old ones (at most 0.1), {} wrong after the first trace (0); CONTROLS (over 99): without the bit {:.2f} %, "
                             "the brightness not read {:.2f} %",
                             wall_goes ? "the wall goes away" : "a wall is put up", share(now), now.changed, now.first_wrong, share(untold), share(unread));
      }
      Followed torches_now;
      Followed torches_before;
      send(false, false);
      CHECK(judge(bits_shader, true, &torches_now));
      CHECK(judge(with_mutant(bits_shader, L"rt_lights.hlsli", "(LightKind(light) & LIGHT_SHADOW_ONLY) != 0u", "false"), true, &torches_before));
      const bool same_words = !torches_now.last_words.empty() && torches_now.last_words == torches_before.last_words;
      part37 = part37 && same_words;
      std::printf("%s 37 a spot light's shadow, 64 traces after its wall changed:%s\n   four torches: every word %s without the bit's branch\n", part37 ? "PASS" : "FAIL",
                  lines.c_str(), same_words ? "as" : "NOT as");
      failures += part37 ? 0 : 1;
      colours = kept_colours;
      kinds = kept_kinds;
    }

    // 33. The neighbour of a pixel past the picture's edge is the one mirrored there: a disk of 32 pixels round every pixel of the
    // left and the lower edge's last 32, and how many of those outside end on the edge's own row of pixels.
    {
      std::mt19937 draw(320);
      std::uniform_int_distribution<int> offset(-32, 32);
      std::vector<Float4> asked;
      while (asked.size() < size_t{2} * 65536) {
        const std::array<int, 2> by = {offset(draw), offset(draw)};
        if ((by[0] * by[0]) + (by[1] * by[1]) > 32 * 32) continue;
        const int x = static_cast<int>(draw() % 32) + by[0];
        const int y = static_cast<int>(HEIGHT) - 1 - static_cast<int>(draw() % 32) + by[1];
        asked.push_back({static_cast<float>(x), static_cast<float>(y), 0.f, 0.f});
        asked.push_back({});
      }
      const auto judge = [&](const Shader& shader, uint32_t* wrong, double* on_edge) {
        std::vector<Float4> found;
        if (!probe(shader, asked, RECONSTRUCTED, &found)) return false;
        uint32_t outside = 0;
        uint32_t edge = 0;
        *wrong = 0;
        for (size_t at = 0; at < found.size(); ++at) {
          const int x = static_cast<int>(asked[at * 2][0]);
          const int y = static_cast<int>(asked[at * 2][1]);
          const int bottom = static_cast<int>(HEIGHT);
          *wrong += (found[at][0] == static_cast<float>(std::abs(x)) && found[at][1] == static_cast<float>((y < bottom) ? y : ((2 * bottom) - 1 - y))) ? 0 : 1;
          outside += (x < 0 || y >= bottom) ? 1 : 0;
          edge += ((x < 0 && found[at][0] == 0.f) || (y >= bottom && found[at][1] == static_cast<float>(bottom - 1))) ? 1 : 0;
        }
        *on_edge = 100.0 * edge / outside;
        return true;
      };
      const Shader neighbours = probe_shader({L"PROBE_NEIGHBOUR"});
      uint32_t wrong = 0;
      uint32_t wrong_clamped = 0;
      double on_edge = 0.0;
      double on_edge_clamped = 0.0;
      CHECK(judge(neighbours, &wrong, &on_edge));
      Shader clamped = with_mutant(neighbours, BRIDGE, "pixel = select(pixel < 0, -pixel, pixel);", "");
      clamped.second = {BRIDGE, "return select(pixel >= size, 2 * size - pixel - 1, pixel);", "return clamp(pixel, 0, size - 1);"};
      CHECK(judge(clamped, &wrong_clamped, &on_edge_clamped));
      const bool part33 = wrong == 0 && wrong_clamped > 0;
      std::printf("%s 33 neighbours past the picture's edge: %u of %zu not the mirrored pixel (0), %.2f %% of those outside end on the edge's own pixels; mutant (held at the edge): %u, %.2f %%\n",
                  part33 ? "PASS" : "FAIL", wrong, asked.size() / 2, on_edge, wrong_clamped, on_edge_clamped);
      failures += part33 ? 0 : 1;
    }

    // 48. The drawn place's mark.
    {
      std::vector<Float4> asked;
      for (uint32_t step = 0; step < 64; ++step) {
        const float distance = 0.1f * std::pow(1.0e5f, static_cast<float>(step) / 63.f);
        const float sky_step = 0.0029994224f + (distance * 0.001f);  // rt_scene.hlsli SurfaceOffset
        for (const float kept : {-distance, distance, sky_step, -sky_step}) {
          asked.push_back({distance, kept, 0.f, 0.f});
          asked.push_back({});
        }
      }
      const auto judge = [&](const Shader& shader, uint32_t* wrong) {
        std::vector<Float4> found;
        if (!probe(shader, asked, RECONSTRUCTED, &found)) return false;
        for (size_t at = 0; at < found.size(); ++at) *wrong += (found[at][0] == ((at % 4 == 0) ? 1.f : 0.f)) ? 0 : 1;
        return true;
      };
      const Shader place = probe_shader({L"PROBE_PLACE"});
      uint32_t wrong = 0;
      uint32_t wrong_by_sign = 0;
      CHECK(judge(place, &wrong));
      CHECK(judge(with_mutant(place, L"rt_di_surface.hlsli", "kept_start.w < -0.5f * position.w", "kept_start.w < 0.f"), &wrong_by_sign));
      const bool part48 = wrong == 0 && wrong_by_sign == 64;
      std::printf("%s 48 a drawn place told by its kept start: %u of %zu wrong; mutant (by the sign alone): %u (must be the 64 with the sky's step toward the camera)\n",
                  part48 ? "PASS" : "FAIL", wrong, asked.size() / 2, wrong_by_sign);
      failures += part48 ? 0 : 1;
    }

    // 35. The drawn triangle: the picture is the wall (or the card) level under the eye, the places from the eye.
    {
      using namespace twattila::dlaa_helper;
      constexpr float AWAY = 400.f;
      constexpr uint32_t SHOWN_FRAMES = 3;
      constexpr uint32_t PIXELS = WIDTH * HEIGHT;
      constexpr uint32_t NONE = 0;
      constexpr uint32_t AMBIENT_KEPT = 65536;  // rt_camera.hlsli PATH_AMBIENT_KEPT
      const uint32_t solid_face = tw_test::DrawnNormal({0.0, 1.0, 0.0}, false);
      const uint32_t plant_face = tw_test::DrawnNormal({0.0, 1.0, 0.0}, true);
      const auto level = [](float height) {
        std::vector<std::array<float, 3>> corners;
        for (const auto& [x, z] : {std::pair{-100.f, -100.f}, {100.f, -100.f}, {100.f, 100.f}, {-100.f, -100.f}, {100.f, 100.f}, {-100.f, 100.f}}) corners.push_back({x, height, z});
        return corners;
      };
      Scene wall;
      Scene nothing;  // near the card
      CHECK(make_scene(level(-AWAY), &wall));
      CHECK(make_scene(level(-500.f), &nothing));
      std::vector<Float4> places(PIXELS);
      for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
        const float x = (static_cast<float>(pixel % WIDTH) + 0.5f - (WIDTH / 2)) * SPACING;
        const float z = (static_cast<float>(pixel / WIDTH) + 0.5f - (HEIGHT / 2)) * SPACING;
        places[pixel] = {x, -AWAY, z, std::hypot(x, AWAY, z)};
      }
      fill(positions_texture.Get(), places.data(), 16);
      fill(last_positions_texture.Get(), places.data(), 16);
      for (const auto& history : history_textures) fill(history.Get(), zero_history.data(), 4);
      const ComPtr<ID3D12Resource> dark = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);  // the trace's own shadow, as the memory reads it: a pixel without its own ray stands out
      fill(dark.Get(), std::vector<uint8_t>(PIXELS, 0).data(), 1);
      CHECK(execute());
      const ComPtr<ID3D12Resource> own_shadow = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
      const ComPtr<ID3D12Resource> share = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
      const std::array<ComPtr<ID3D12Resource>, 2> starts = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT)};
      const std::array<Float4, 4> no_sun = {};
      const ComPtr<ID3D12Resource> last_sun = default_buffer(no_sun.data(), sizeof(no_sun));
      const ComPtr<ID3D12Resource> drawn = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT);
      ComPtr<ID3D12Resource> last_drawn;  // three slices, the third beside the last trace's places
      constexpr uint32_t BOUNCE_SLICE = 1;
      ComPtr<ID3D12Resource> bounce_places;  // the last trace's places in BOUNCE_SLICE, no surface in the other
      {
        const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC desc = drawn->GetDesc();
        desc.DepthOrArraySize = 3;
        CHECK(SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&last_drawn))));
        desc.DepthOrArraySize = 2;
        desc.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
        CHECK(SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&bounce_places))));
        const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = bounce_places.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = BOUNCE_SLICE};
        const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = positions_texture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        CHECK(execute());
      }
      // Both trace's normals: `face` this one's, `last_face` the last one's in `last_slice`, the others none.
      const auto fill_faces = [&](uint32_t face, uint32_t last_face, uint32_t last_slice) {
        for (const uint32_t slice : {0u, 1u, 2u, 3u}) {
          uint32_t texel = NONE;
          if (slice == last_slice) texel = last_face;
          if (slice == 3) texel = face;
          fill(drawn.Get(), std::vector<uint32_t>(PIXELS, texel).data(), 4);
          if (slice < 3) {
            const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = last_drawn.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = slice};
            const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = drawn.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
            if (!execute()) return false;
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
          }
          if (!execute()) return false;
        }
        staging.clear();
        return true;
      };
      constexpr std::array<Float4, 4> EYE_ROWS = {{{AWAY / 1.6f, 0.f, 0.f, 0.f}, {0.f, 0.f, -AWAY / 0.9f, 0.f}, {0.f, -1.f, 0.f, -0.1f}, {0.f, -1.f, 0.f, 0.f}}};
      const auto set_eye = [&](Pass* pass, uint32_t path_flags) {
        constexpr Float4 STILL = {0.f, 0.f, 0.f, 1.f};
        set_bytes(pass, "Paths", "view_projection", EYE_ROWS.data(), sizeof(EYE_ROWS));
        set_bytes(pass, "Paths", "previous_view_projection", EYE_ROWS.data(), sizeof(EYE_ROWS));
        set_bytes(pass, "Paths", "trace_step", STILL.data(), sizeof(STILL));
        set_uint(pass, "Paths", "path_flags", path_flags);
      };
      // The G-buffer normal in the plane of the wall's and +x: x its part along +x. Gloss 0: the game's shine is then 100 degrees wide and every lamp here stands in it;
      // at `surface`'s gloss of a half it is 1.5 degrees wide, and the rows on the shine would compare 0 with 0.
      const auto show = [&](double x) {
        std::vector<std::array<uint32_t, 4>> shown_surface = surface;
        const auto byte = [](double part) { return static_cast<uint32_t>(std::lround(((part * 0.5) + 0.5) * 255.0)); };
        for (auto& texel : shown_surface) texel[0] = byte(x) | (byte(std::sqrt(1.0 - (x * x))) << 8) | (128u << 16);
        fill(surface_texture.Get(), shown_surface.data(), 16);
        fill(previous_surface_texture.Get(), shown_surface.data(), 16);
        return execute();
      };
      // The lamp 5 m to the side the normal leans to, `height` over the wall's plane; or the sun, `height` the sine over it.
      struct View {
        ID3D12Resource* around = nullptr;
        float height = 0.f;
        uint32_t face = 0;
        uint32_t last_face = 0;
        bool sunny = false;
        uint32_t kind = 0;
        bool bounce_slice = false;  // the last trace's places and normals in the slice the Light Bounce keeps
      };
      struct Shown {
        double light = 0.0, matte = 0.0, shine = 0.0;  // the light's red, its two parts' (means)
        uint32_t lit = 0;                              // pixels with any of them
        double history = 0.0;                          // what a pixel's reservoir counts after the temporal pass (mean)
        uint32_t memory_dark = 0, trace_dark = 0;      // pixels the sun does not wholly reach, by the memory's ray, by the trace's own
        uint32_t bits = 0;                             // pixels the torch reaches by rt_lights
        double sun_share = 0.0;                        // the memory's share of the sun, the factor of the game's own sun light (mean)
      };
      const auto kept_lists = tile_lists;
      const auto kept_previous = previous;
      const auto put_light = [&](const View& view) {
        std::vector<std::array<float, 4>> eye_sun = sun;
        const std::array<float, 3> toward = {std::sqrt(1.f - (view.height * view.height)), view.height, 0.f};
        eye_sun[0] = view.sunny ? std::array<float, 4>{toward[0], toward[1], toward[2], 1.f} : std::array<float, 4>{};
        eye_sun[1] = {0.f, 0.f, 0.f, 1.f};
        eye_sun[2] = {0.004f, 0.004f, 0.004f, 0.004f};
        fill(sun_texture.Get(), eye_sun.data(), 16);
        lights[0] = {5.f, view.height - AWAY, 0.f, 20.f};
        colours[0] = {10.f, 10.f, 10.f, 1.f};
        kinds = {};
        kinds[0] = view.kind;
        previous[0] = 0xFFFFFF00u;
        light_total = view.sunny ? 0u : 1u;
        light_size = 0.1f;
        for (auto& tile_list : tile_lists) tile_list.assign(light_total, 0u);
        scene_tlas = view.around;
        return fill_faces(view.face, view.last_face, view.bounce_slice ? BOUNCE_SLICE : 2u);
      };
      const auto with_faces = [&](const View& view) {
        std::map<std::string, Bound> bound = di_bound();
        bound["geo_normals"] = {(view.face != NONE) ? drawn.Get() : nullptr, DXGI_FORMAT_R32_UINT};
        bound["previous_geo_normals"] = {(view.face != NONE) ? last_drawn.Get() : nullptr, DXGI_FORMAT_R32_UINT};
        bound["previous_positions"] = {bounce_places.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT};
        bound["sun_share"] = {share.Get(), DXGI_FORMAT_R16G16_FLOAT};
        bound["visibility"] = {dark.Get(), DXGI_FORMAT_R8_UNORM};
        bound["di_sun_origin[0]"] = {starts[0].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
        bound["di_sun_origin[1]"] = {starts[1].Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
        bound["di_last_sun"] = {last_sun.Get(), DXGI_FORMAT_UNKNOWN, 4, sizeof(Float4)};
        return bound;
      };
      // The memory's passes over SHOWN_FRAMES frames: initial, temporal, spatial, shade, the shade in two parts (torches alone).
      using Steps = std::array<Pass*, 5>;
      const auto look = [&](const Steps& steps, const View& view, Shown* found) {
        if (!put_light(view)) return false;
        for (const auto& history : history_textures) fill(history.Get(), zero_history.data(), 4);  // rt_lights' own bits (look_by_bits) say there "no surface of the torches' memory"
        std::vector<uint32_t> mask;
        std::vector<std::array<uint32_t, 4>> members;
        mask_and_members(false, &mask, &members);
        fill(mask_texture.Get(), mask.data(), 4);
        fill(members_texture.Get(), members.data(), 16);
        if (!execute()) return false;
        staging.clear();
        keep_lights();
        const std::map<std::string, Bound> bound = with_faces(view);
        for (Pass* step : steps) bind_pass(step, bound);
        const size_t ran_steps = view.sunny ? 4 : 5;
        for (uint32_t frame = 1; frame <= SHOWN_FRAMES; ++frame) {
          for (Pass* step : steps) {
            set_constants(step, frame, ((frame == 1) ? 0u : DI_HISTORY) | (view.sunny ? DI_SUN : 0u), RECONSTRUCTED);
            set_eye(step, ((frame % 2 == 0) ? PARITY : 0u) | (view.bounce_slice ? AMBIENT_KEPT : 0u));
            if (view.bounce_slice) set_uint(step, "Paths", "previous_positions_slice", BOUNCE_SLICE);
            if (view.sunny) {
              const RTXDI_Parameters settings =
                  MakeDiParameters(WithoutSky(FULLSAMPLE_ULTRA), HISTORY_R, 0, {.reservoirs = layout, .arrays = arrays(), .permutation_random = frame * 2654435761u});
              constexpr float CONE = 0.005f;
              set_bytes(step, "Lights", "di_settings", &settings, sizeof(settings));
              set_bytes(step, "Settings", "sun_cone", &CONE, sizeof(CONE));
            }
          }
          for (size_t step = 0; step < ran_steps; ++step) {
            if (!dispatch(steps[step])) return false;
          }
          if (frame < SHOWN_FRAMES) last_array = arrays().shadingInputBufferIndex;
        }
        const std::vector<uint8_t> kept = read_buffer(reservoirs.Get(), arrays().temporalResamplingOutputBufferIndex * array_bytes, array_bytes);
        last_array = 0;
        *found = {};
        uint64_t counted = 0;
        for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
          RTXDI_PackedDIReservoir reservoir;
          std::memcpy(&reservoir, kept.data() + (size_t{place(pixel % WIDTH, pixel / WIDTH)} * sizeof(reservoir)), sizeof(reservoir));
          counted += reservoir.mVisibility >> 18;
        }
        found->history = static_cast<double>(counted) / PIXELS;
        if (view.sunny) {
          const std::vector<uint8_t> shares = read_texture(share.Get(), 4);
          for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) {
            found->memory_dark += (half(shares, (size_t{pixel} * 2) + 1) == 1.0) ? 0 : 1;
            found->sun_share += half(shares, size_t{pixel} * 2) / PIXELS;
          }
          return true;
        }
        const std::vector<uint8_t> light = read_texture(light_textures[0].Get(), 8);
        const std::vector<uint8_t> matte = read_texture(pair_textures[0].Get(), 8);
        const std::vector<uint8_t> shine = read_texture(pair_textures[1].Get(), 8);
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
          const std::array<double, 3> parts = {half(light, pixel * 4), half(matte, pixel * 4), half(shine, pixel * 4)};
          found->light += parts[0] / PIXELS;
          found->matte += parts[1] / PIXELS;
          found->shine += parts[2] / PIXELS;
          found->lit += (parts[0] + parts[1] + parts[2] > 0.0) ? 1 : 0;
        }
        return true;
      };
      // rt_lights' own bits.
      const auto look_by_bits = [&](const Shader& shader, const View& view, Shown* found) {
        Pass pass;
        if (!make_pass(shader, &pass) || !put_light(view)) return false;
        bind_pass(&pass, with_faces(view));
        set_constants(&pass, 1, 0, 0);
        set_eye(&pass, 0);
        fill(mask_texture.Get(), unwritten.data(), 4);
        if (!execute() || !dispatch(&pass)) return false;
        const std::vector<uint32_t> words = bits_read();
        for (uint32_t pixel = 0; pixel < PIXELS; ++pixel) found->bits += (bit_of(words, pixel % WIDTH, pixel / WIDTH, 0) == 1) ? 1 : 0;
        return true;
      };
      // The trace's own sun ray.
      const auto look_by_trace = [&](const Shader& shader, const View& view, Shown* found) {
        constexpr uint32_t SUN_SHADOWS = 1u;
        Pass pass;
        if (!make_pass(shader, &pass) || !put_light(view)) return false;
        std::map<std::string, Bound> bound = with_faces(view);
        bound["visibility"] = {own_shadow.Get(), DXGI_FORMAT_R8_UNORM};
        bind_pass(&pass, bound);
        set_constants(&pass, 1, 0, SUN_SHADOWS);
        set_eye(&pass, 0);
        if (!dispatch(&pass)) return false;
        const std::vector<uint8_t> seen = read_texture(own_shadow.Get(), 1);
        found->trace_dark = static_cast<uint32_t>(PIXELS - std::ranges::count(seen, uint8_t{255}));
        return true;
      };

      const Shader pair_shader = {.file = L"rt_di_shade.hlsl", .defines = {L"PATH_DI", L"DI_PAIR"}};
      const Shader trace_shader = {.file = L"rt_trace.cs_6_5.hlsl", .defines = {}};
      Pass pair;
      CHECK(make_pass(pair_shader, &pair));
      const Steps shipped_steps = {&passes[0], &passes[1], &passes[2], &passes[3], &pair};
      // The passes with one text changed (`second`: another), those of `changed` built anew.
      std::array<std::array<Pass, 5>, 11> planted_passes;
      size_t planted_count = 0;
      const auto planted = [&](std::initializer_list<size_t> changed, const wchar_t* file, const char* from, const char* to, const Shader::Mutant& second, Steps* steps) {
        std::array<Pass, 5>& built = planted_passes[planted_count++];
        *steps = shipped_steps;
        for (const size_t step : changed) {
          Shader shader = with_mutant((step < 4) ? shipped[step] : pair_shader, file, from, to);
          shader.second = second;
          if (!make_pass(shader, &built[step])) return false;
          (*steps)[step] = &built[step];
        }
        return true;
      };
      constexpr const wchar_t* RAYS = L"rt_scene.hlsli";
      constexpr const char* RULE_OF_THE_RAY = "if (UnderLitFace(face, to_light / light_distance)) return false;";
      constexpr const char* RULE_OF_THE_TARGET = "if (UnderLitFace(DiFace(surface, light_sample), normalize(light_sample.position - surface.origin))) return 0.f;";
      constexpr const char* OWN_SIDE = "((dot(direction, face) >= 0.f) ? face : -face)";
      const auto near_to = [](double value, double right) { return right > 0.0 && std::abs((value / right) - 1.0) <= 0.01; };

      // The wall and the torch.
      CHECK(show(std::sin(std::numbers::pi / 3.0)));
      const View before = {.around = wall.tlas.Get(), .height = 1.f, .face = solid_face, .last_face = solid_face};
      View behind = before;
      behind.height = -1.f;
      const View before_today = {.around = wall.tlas.Get(), .height = 1.f};
      View no_last = before;
      no_last.last_face = NONE;
      Shown lit, hidden, today, unkept;
      CHECK(look(shipped_steps, before, &lit));
      CHECK(look(shipped_steps, behind, &hidden));
      CHECK(look(shipped_steps, before_today, &today));
      CHECK(look(shipped_steps, no_last, &unkept));
      CHECK(look_by_bits(bits_shader, before, &lit));
      CHECK(look_by_bits(bits_shader, behind, &hidden));
      Shown no_rule, ray_alone, target_alone, other_slice;
      {
        Steps steps;
        CHECK(planted({0, 1, 2, 3, 4}, SURFACE, RULE_OF_THE_RAY, "", {BRIDGE, RULE_OF_THE_TARGET, ""}, &steps) && look(steps, behind, &no_rule));
        CHECK(planted({0, 1, 2, 3, 4}, BRIDGE, RULE_OF_THE_TARGET, "", {}, &steps) && look(steps, behind, &ray_alone));
        CHECK(planted({0, 1, 2, 3, 4}, SURFACE, RULE_OF_THE_RAY, "", {}, &steps) && look(steps, behind, &target_alone));
        CHECK(planted({1}, L"rt_camera.hlsli", "previous_positions_slice : 2u)", "previous_positions_slice : 1u)", {}, &steps) && look(steps, before, &other_slice));
        CHECK(look_by_bits(with_mutant(bits_shader, L"rt_lights.hlsli", RULE_OF_THE_RAY, ""), behind, &no_rule));
      }
      const bool wall_right = hidden.lit == 0 && hidden.bits == 0 && near_to(lit.light, today.light) && near_to(lit.matte, today.matte) && near_to(lit.shine, today.shine) && lit.bits == PIXELS
                              && lit.history > 1.5 && std::abs(lit.history - today.history) <= 0.01 * today.history && unkept.history == 1.0 && near_to(unkept.light, today.light);
      const bool wall_faults = no_rule.lit > PIXELS / 2 && no_rule.bits > PIXELS / 2 && ray_alone.lit == 0 && target_alone.lit == 0 && other_slice.history == 1.0;

      // The last trace's places and normals in the Light Bounce's slice.
      View in_bounce = before;
      in_bounce.bounce_slice = true;
      Shown bounce_slice, wrong_bounce_slice;
      CHECK(look(shipped_steps, in_bounce, &bounce_slice));
      {
        Steps steps;
        CHECK(planted({1}, L"rt_camera.hlsli", "? previous_positions_slice : 2u)", "? (1u - previous_positions_slice) : 2u)", {}, &steps) && look(steps, in_bounce, &wrong_bounce_slice));
      }
      const bool slices_right = std::abs(bounce_slice.history - today.history) <= 0.01 * today.history && near_to(bounce_slice.light, today.light) && wrong_bounce_slice.history == 1.0;

      // The wall as a body that comes toward the eye between two traces: 81 pixels asked whether their history counts as moved and whether it sees a torch half a metre
      // over the wall.
      const Shader drawn_shader = probe_shader({L"PROBE_MOVED", L"PROBE_DRAWN", L"DI_CONSERVATIVE"});
      constexpr const char* KNOWN = "const float known = exact ? (";
      struct Moved {
        uint32_t gone = 0;
        uint32_t seeing = 0;
      };
      const auto moved_wall = [&](const Shader& shader, const View& view, const std::vector<Float4>& last_places, Moved* found, const Float4& eye = {}) {
        fill(last_positions_texture.Get(), last_places.data(), 16);
        if (!execute() || !put_light(view)) return false;
        std::vector<Float4> asked;
        for (uint32_t y = 1; y <= 9; ++y) {
          for (uint32_t x = 1; x <= 9; ++x) {
            asked.push_back({static_cast<float>(x * WIDTH / 10), static_cast<float>(y * HEIGHT / 10), 0.f, 1.f});
            asked.push_back({});
          }
        }
        std::vector<Float4> results;
        if (!probe(shader, asked, RECONSTRUCTED, &results, 0, EYE_ROWS, {}, {}, {},
                   {{"geo_normals", {drawn.Get(), DXGI_FORMAT_R32_UINT}}, {"previous_geo_normals", {last_drawn.Get(), DXGI_FORMAT_R32_UINT}}}, eye)) {
          return false;
        }
        found->gone = static_cast<uint32_t>(std::ranges::count_if(results, [](const Float4& result) { return result[0] != 0.f; }));
        found->seeing = static_cast<uint32_t>(std::ranges::count_if(results, [](const Float4& result) { return result[1] != 0.f; }));
        return true;
      };
      const auto lower = [&](float by) {
        std::vector<Float4> came = places;
        for (Float4& place : came) {
          place[1] -= by;
          place[3] = std::hypot(place[0], place[1], place[2]);
        }
        return came;
      };
      Moved stays, creeps, steps_up, comes, by_depth, by_long_step, other_triangle, any_plane;
      CHECK(moved_wall(drawn_shader, before, places, &stays));
      CHECK(moved_wall(drawn_shader, before, lower(0.0015f), &creeps));
      CHECK(moved_wall(drawn_shader, before, lower(0.005f), &steps_up));
      CHECK(moved_wall(drawn_shader, before, lower(0.012f), &comes));
      CHECK(moved_wall(with_mutant(drawn_shader, L"rt_camera.hlsli", KNOWN, "const float known = false ? ("), before, lower(0.012f), &by_depth));
      CHECK(moved_wall(with_mutant(drawn_shader, L"rt_camera.hlsli", "length(place.xyz) / 65536.f", "length(place.xyz) / 256.f"), before, lower(0.012f), &by_long_step));
      View leaning = before;  // another triangle stands there today: 80 degrees over, its plane 2 mm from the last place
      leaning.face = tw_test::DrawnNormal({std::sin(80.0 * std::numbers::pi / 180.0), std::cos(80.0 * std::numbers::pi / 180.0), 0.0}, false);
      CHECK(moved_wall(drawn_shader, leaning, lower(0.012f), &other_triangle));
      CHECK(moved_wall(with_mutant(drawn_shader, L"rt_camera.hlsli", "if (exact && dot(normal, face.normal) < 0.999f) continue;", ""), leaning, lower(0.012f), &any_plane));
      Shown coming;  // its last places still 12 mm lower
      fill(last_positions_texture.Get(), lower(0.012f).data(), 16);
      CHECK(execute() && look(shipped_steps, before, &coming));

      // The wall 4 m from the eye, the camera 900 m from the map's middle.
      Moved near_still, near_unknown;
      {
        std::mt19937 noise(35);
        const auto near_places = [&] {
          std::vector<Float4> close = places;
          for (Float4& place : close) {
            place = {place[0] * 0.01f, (-4.f) + std::normal_distribution<float>(0.f, 5e-5f)(noise), place[2] * 0.01f, 0.f};
            place[3] = std::hypot(place[0], place[1], place[2]);
          }
          return close;
        };
        constexpr Float4 FAR_FROM_THE_MIDDLE = {900.f, 0.f, 0.f, 1.f};
        fill(positions_texture.Get(), near_places().data(), 16);
        const std::vector<Float4> last_near = near_places();
        CHECK(moved_wall(drawn_shader, before, last_near, &near_still, FAR_FROM_THE_MIDDLE));
        CHECK(moved_wall(with_mutant(drawn_shader, L"rt_camera.hlsli", KNOWN, "const float known = exact ? 0.f * ("), before, last_near, &near_unknown, FAR_FROM_THE_MIDDLE));
        fill(positions_texture.Get(), places.data(), 16);
        fill(last_positions_texture.Get(), places.data(), 16);
        CHECK(execute());
      }
      const bool moves_right = stays.gone == 0 && stays.seeing == 81 && creeps.gone == 0 && creeps.seeing == 81 && steps_up.gone == 81 && steps_up.seeing == 81 && comes.gone == 81
                               && comes.seeing == 81 && std::abs(coming.history - today.history) <= 0.01 * today.history && near_to(coming.light, today.light) && near_still.gone == 0 && other_triangle.gone == 81
                               && other_triangle.seeing == 81;
      const bool moves_faults = by_depth.gone == 0 && by_depth.seeing == 0 && by_long_step.gone == 0 && by_long_step.seeing == 0 && near_unknown.gone > 4 && any_plane.gone == 0 && any_plane.seeing == 0;

      // The card and the torch, the game's light and a real torch's.
      CHECK(show(std::cos(std::numbers::pi / 9.0)));
      bool card_right = true;
      bool card_faults = true;
      std::string card_lines;
      Steps shining;
      Steps unmarked;
      CHECK(planted({3, 4}, L"rt_di_shade.hlsl", "surface.face.plant && UnderTriangle(surface.face, light_sample.position - surface.origin)", "false", {}, &shining));
      CHECK(planted({0}, L"rt_di_initial.hlsl", "at_place ? -position.w : (((di_flags & DI_SKY) != 0u) ? sky_step : position.w)", "((di_flags & DI_SKY) != 0u) ? sky_step : position.w", {}, &unmarked));
      for (const uint32_t kind : {0u, 8u}) {
        View card = {.around = nothing.tlas.Get(), .height = 1.f, .face = plant_face, .last_face = plant_face, .kind = kind};
        View card_today = {.around = nothing.tlas.Get(), .height = 1.f, .kind = kind};
        Shown over, over_today, under, under_today, not_hidden, not_marked;
        CHECK(look(shipped_steps, card, &over));
        CHECK(look(shipped_steps, card_today, &over_today));
        card.height = card_today.height = -1.f;
        CHECK(look(shipped_steps, card, &under));
        CHECK(look(shipped_steps, card_today, &under_today));
        CHECK(look(shining, card, &not_hidden));
        CHECK(look(unmarked, card, &not_marked));
        const double colour = (180.0 / 255.0) * (180.0 / 255.0) * (1.0 - (10.0 / 255.0));  // tw_point_light.hlsli TwPointLightMatteColour of `surface`
        card_right = card_right && near_to(over.light, over_today.light) && near_to(over.matte, over_today.matte) && near_to(over.shine, over_today.shine) && under_today.shine > 0.0
                     && under.shine == 0.0 && near_to(under.matte, under_today.matte) && near_to(under.light, under.matte * colour);
        card_faults = card_faults && not_hidden.shine > 0.0 && not_hidden.light > under.light && not_marked.shine > 0.0;
        card_lines += std::format("\n   {}: before it {:.5f} (matt {:.5f}, shine {:.5f}), today {:.5f} ({:.5f}, {:.5f}); behind it {:.5f} ({:.5f}, {:.5f}), today {:.5f} ({:.5f}, {:.5f}); mutants behind it: the "
                                  "shine not hidden {:.5f} ({:.5f}), the start not marked ({:.5f})",
                                  (kind == 0) ? "the game's light" : "a real torch", over.light, over.matte, over.shine, over_today.light, over_today.matte, over_today.shine, under.light, under.matte,
                                  under.shine, under_today.light, under_today.matte, under_today.shine, not_hidden.light, not_hidden.shine, not_marked.shine);
      }

      // The wall and the sun.
      CHECK(show(std::sin(std::numbers::pi / 3.0)));
      const auto low = static_cast<float>(std::sin(10.0 * std::numbers::pi / 180.0));
      const View sun_before = {.around = wall.tlas.Get(), .height = low, .face = solid_face, .last_face = solid_face, .sunny = true};
      View sun_behind = sun_before;
      sun_behind.height = -low;
      Shown sun_lit, sun_through, sun_asked, sun_near_side;
      CHECK(look(shipped_steps, sun_before, &sun_lit) && look_by_trace(trace_shader, sun_before, &sun_lit));
      CHECK(look(shipped_steps, sun_behind, &sun_through) && look_by_trace(trace_shader, sun_behind, &sun_through));
      {
        Steps steps;
        CHECK(planted({3}, L"rt_di_shade.hlsl", "const float seen = SunSeen(", "const float seen = UnderLitFace(surface.face, direction) ? 0.f : SunSeen(", {}, &steps)
              && look(steps, sun_behind, &sun_asked));
        constexpr const char* OWN_RAY = "float2 result = SunRay(start, toward, SUN_RAYS_GRASS_APART, unselfed ? sheet : NO_SHEET, start_t_min);";
        const std::string asked = std::string(OWN_RAY) + " if (UnderLitFace(DrawnFaceAt(int2(id.xy), start_place), toward)) result = 0.f;";
        CHECK(look_by_trace(with_mutant(trace_shader, L"rt_sun_pixel.hlsli", OWN_RAY, asked.c_str()), sun_behind, &sun_asked));
        CHECK(planted({0, 1, 2, 3}, RAYS, OWN_SIDE, "face", {}, &steps) && look(steps, sun_behind, &sun_near_side));
        CHECK(look_by_trace(with_mutant(trace_shader, RAYS, OWN_SIDE, "face"), sun_behind, &sun_near_side));
      }
      const bool sun_right = sun_lit.memory_dark == 0 && sun_lit.trace_dark == 0 && sun_through.memory_dark == 0 && sun_through.trace_dark == 0;
      const bool sun_faults = sun_asked.memory_dark == PIXELS && sun_asked.trace_dark == PIXELS && sun_near_side.memory_dark == PIXELS && sun_near_side.trace_dark == PIXELS;

      // P14: the wall seen from its other side holds its front's normal, away from the eye. The torches take it turned, the game's own sun light does not: the sun shines
      // from that normal's side.
      const auto show_level = [&](bool away) {
        std::vector<std::array<uint32_t, 4>> shown_surface = surface;
        // The opposite normal is each byte's 255 - byte, as the helper turns it (TurnToFace): 128 on both sides would lean the two 0.45 degrees apart along x and
        // along z, 4 % of the light of a lamp 11 degrees over the wall.
        for (auto& texel : shown_surface) texel[0] = (128u | (255u << 8) | (128u << 16) | (128u << 24)) ^ (away ? 0xFFFFFFu : 0u);
        fill(surface_texture.Get(), shown_surface.data(), 16);
        fill(previous_surface_texture.Get(), shown_surface.data(), 16);
        return execute();
      };
      Shown front, sheet, sheet_behind, sheet_sun, not_turned, sun_turned;
      CHECK(show_level(false) && look(shipped_steps, before, &front));
      CHECK(show_level(true) && look(shipped_steps, before, &sheet) && look(shipped_steps, behind, &sheet_behind) && look(shipped_steps, sun_behind, &sheet_sun));
      {
        Steps steps;
        CHECK(planted({0, 1, 2, 3, 4}, BRIDGE, "if (surface.face.plant || all(surface.face.normal == 0.f)) return;", "return;", {}, &steps) && look(steps, before, &not_turned));
        CHECK(planted({0, 1, 2, 3}, BRIDGE, "texel.x ^= surface.turned;  // the game multiplies the sun with its own normal", "", {}, &steps) && look(steps, sun_behind, &sun_turned));
      }
      const bool sheet_right = near_to(sheet.light, front.light) && near_to(sheet.matte, front.matte) && sheet_behind.lit == 0 && std::abs(sheet_sun.sun_share - 1.0) <= 0.01;
      const bool sheet_faults = not_turned.lit == 0 && sun_turned.sun_share == 0.0;

      const bool part35 = wall_right && wall_faults && slices_right && moves_right && moves_faults && card_right && card_faults && sun_right && sun_faults && sheet_right && sheet_faults;
      std::printf("%s 35 the drawn triangle: a torch behind the wall lights %u pixels and %u bits (0), before it %.5f of today's light, %u bits (%u); a reservoir counts %.3f (today %.3f), without the "
                  "last normals %.3f (1)%s\n   mutants: no rule %u pixels, %u bits; the ray's rule alone %u, the target's alone %u (0); the last normals of another slice %.3f (1)\n",
                  part35 ? "PASS" : "FAIL", hidden.lit, hidden.bits, lit.light / today.light, lit.bits, PIXELS, lit.history, today.history, unkept.history,
                  (wall_right && wall_faults) ? "" : " WRONG", no_rule.lit, no_rule.bits, ray_alone.lit, target_alone.lit, other_slice.history);
      std::printf("   the Light Bounce's slice%s: a reservoir counts %.3f, %.5f of today's light; mutant (the normals of the other slice) %.3f (1)\n", slices_right ? "" : " WRONG",
                  bounce_slice.history, bounce_slice.light / today.light, wrong_bounce_slice.history);
      std::printf("   the wall comes up%s, of 81 pixels' histories moved / seeing the torch: still %u / %u, 1.5 mm %u / %u (0 / 81), 5 mm %u / %u, 12 mm %u / %u (81 / 81), its light %.5f of today's, a "
                  "reservoir counts %.3f; still, 4 m away, with float32's noise %u (0); mutants at 12 mm: the depth's error %u / %u, a longer step %u / %u (0 / 0); nothing for the noise %u (over 4); another "
                  "triangle there today %u / %u (81 / 81), its plane asked all the same %u / %u (0 / 0)\n",
                  (moves_right && moves_faults) ? "" : " WRONG", stays.gone, stays.seeing, creeps.gone, creeps.seeing, steps_up.gone, steps_up.seeing, comes.gone, comes.seeing,
                  coming.light / today.light, coming.history, near_still.gone, by_depth.gone, by_depth.seeing, by_long_step.gone, by_long_step.seeing, near_unknown.gone, other_triangle.gone, other_triangle.seeing, any_plane.gone,
                  any_plane.seeing);
      std::printf("   the card%s:%s\n   the sun%s: pixels it does not reach, by the memory's ray and the trace's own: before the wall %u, %u, behind it %u, %u (0 each); mutants behind it: asked as a torch %u, "
                  "%u, from the eye's side %u, %u (all)\n",
                  (card_right && card_faults) ? "" : " WRONG", card_lines.c_str(), (sun_right && sun_faults) ? "" : " WRONG", sun_lit.memory_dark, sun_lit.trace_dark, sun_through.memory_dark,
                  sun_through.trace_dark, sun_asked.memory_dark, sun_asked.trace_dark, sun_near_side.memory_dark, sun_near_side.trace_dark);
      std::printf("   the wall seen from its other side%s: the torch before it %.5f of the turned normal's light (1), behind it %u pixels (0), the sun's share on the game's normal's side %.4f (1); mutants: "
                  "not turned %u pixels (0), the sun asked with the turned normal %.4f (0)\n",
                  (sheet_right && sheet_faults) ? "" : " WRONG", sheet.light / front.light, sheet_behind.lit, sheet_sun.sun_share, not_turned.lit, sun_turned.sun_share);
      failures += part35 ? 0 : 1;
      tile_lists = kept_lists;
      previous = kept_previous;
      kinds = {};
      light_total = LIGHTS;
      scene_tlas = floor_scene.tlas.Get();
      fill(surface_texture.Get(), surface.data(), 16);
      fill(previous_surface_texture.Get(), surface.data(), 16);
    }

    // 36. The torches against their tile's box first (rt_lights.hlsli TileBoxHold, TileNear): every word as with every torch asked by every
    // pixel. 128 torches, reaches of 0.05 to 20 m; depth edges of 3 m beside 60 m and the sky's edge through tiles, whole tiles of sky, a
    // place that is no number, and a hidden sheet 0.3 to 1.4 m over the floor, past which the rays start with Rays Start Past Hidden Shapes.
    {
      constexpr uint32_t TORCHES = 128;
      constexpr uint32_t START_PAST = 2147483648u;
      constexpr uint32_t AMBIENT_HISTORY = 16384;
      constexpr uint32_t TRACES = 3;
      constexpr uint32_t EDGES_FROM = 2880;  // the pixels right of it: stripes of 44, 17 m over the floor and 40 m under it
      std::vector<std::array<float, 3>> solid = wall_at(3.f);
      solid.insert(solid.end(), triangles.begin(), triangles.end());
      const std::array<std::array<float, 3>, 4> sheet = {{{-10.f, 0.3f, -8.f}, {0.f, 1.4f, -8.f}, {0.f, 1.4f, 8.f}, {-10.f, 0.3f, 8.f}}};
      for (const size_t corner : {0, 1, 2, 0, 2, 3}) solid.push_back(sheet[corner]);
      Scene hidden;
      CHECK(make_scene(solid, &hidden));
      std::vector<Float4> places(size_t{WIDTH} * HEIGHT);
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const float height = (x < EDGES_FROM) ? 0.f : (((x / 44) & 1) != 0 ? 17.f : -40.f);
          if (y >= 300 || x >= 1204) places[(size_t{y} * WIDTH) + x] = shown(x, y, height);
        }
      }
      places[(size_t{1500} * WIDTH) + 1002][0] = std::numeric_limits<float>::quiet_NaN();
      std::mt19937 draw(396);
      std::uniform_real_distribution<float> unit(0.f, 1.f);
      for (uint32_t torch = 0; torch < TORCHES; ++torch) {
        const float side = ((torch & 4) != 0) ? -1.f : 1.f;
        switch (torch & 3) {
          case 0:  // over the sheet: the floor itself is out of its reach
            lights[torch] = {-10.f + (10.f * unit(draw)), 2.f, -8.f + (16.f * unit(draw)), 0.7f + (1.1f * unit(draw))};
            break;
          case 1:
            lights[torch] = {-22.f + (32.f * unit(draw)), side * 0.5f * unit(draw), -12.f + (24.f * unit(draw)), 0.05f + (0.95f * unit(draw))};
            break;
          case 2:
            lights[torch] = {-24.f + (48.f * unit(draw)), side * (0.5f + (2.f * unit(draw))), -14.f + (28.f * unit(draw)), 4.f + (16.f * unit(draw))};
            break;
          default: {  // at the depth edges
            const Float4 at = shown(EDGES_FROM + (draw() % (WIDTH - EDGES_FROM)), draw() % HEIGHT, (side > 0.f) ? 16.5f : -39.f);
            lights[torch] = {at[0], at[1], at[2], 0.5f + (6.f * unit(draw))};
          }
        }
        colours[torch] = {1.f, 1.f, 1.f, 1.f};
        previous[torch >> 2] = (previous[torch >> 2] & ~(0xFFu << ((torch & 3) * 8))) | (torch << ((torch & 3) * 8));
      }
      const ComPtr<ID3D12Resource> irradiance_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      const std::vector<uint64_t> dark(places.size(), 0u);
      fill(positions_texture.Get(), places.data(), 16);
      fill(last_positions_texture.Get(), places.data(), 16);
      CHECK(execute());
      staging.clear();
      // The mask with the tiles' lists, both histories, the torch light and the lists as sets after TRACES traces, each with the last one's history.
      using Written = std::array<std::vector<uint8_t>, 5>;
      const std::vector<std::array<uint32_t, 4>> no_members(size_t{TILES_X} * TILES_Y);
      const auto run = [&](const Shader& shader, uint32_t path_flags, Written* written, uint32_t trace_flags = 0u) {
        Pass pass;
        if (!make_pass(shader, &pass)) return false;
        scene_tlas = hidden.tlas.Get();
        std::map<std::string, Bound> bound = di_bound();
        bound["torch_irradiance"] = {irradiance_texture.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT};
        bind_pass(&pass, bound);
        fill(mask_texture.Get(), unwritten.data(), 4);
        fill(history_textures[0].Get(), zero_history.data(), 4);
        fill(history_textures[1].Get(), zero_history.data(), 4);
        fill(irradiance_texture.Get(), dark.data(), 8);
        fill(members_texture.Get(), no_members.data(), 16);
        light_total = TORCHES;
        light_size = 0.1f;
        bool ran = execute();
        for (uint32_t trace = 0; ran && trace < TRACES; ++trace) {
          set_constants(&pass, trace + 1, 0, RECONSTRUCTED | trace_flags);
          set_view(&pass, path_flags | ((trace > 0) ? LIGHT_HISTORY | AMBIENT_HISTORY : 0u) | (((trace & 1) != 0) ? PARITY : 0u), 0.f);
          ran = dispatch(&pass);
        }
        light_total = LIGHTS;
        light_size = 0.f;
        scene_tlas = floor_scene.tlas.Get();
        staging.clear();
        if (!ran) return false;
        *written = {read_texture(mask_texture.Get(), 4), read_texture(history_textures[0].Get(), 4), read_texture(history_textures[1].Get(), 4),
                    read_texture(irradiance_texture.Get(), 8), read_texture(members_texture.Get(), 16)};
        return true;
      };
      const auto others = [](const Written& now, const Written& then) {
        size_t words = 0;
        for (size_t plane = 0; plane < now.size(); ++plane) {
          for (size_t at = 0; at < now[plane].size(); at += 4) words += (std::memcmp(now[plane].data() + at, then[plane].data() + at, 4) != 0) ? 1 : 0;
        }
        return words;
      };
      // The tiles with a torch in their list from which the box (by the shader's own sums) keeps others away.
      const auto spared = [&](const Written& written, uint32_t path_flags, double* asked) {
        size_t tiles = 0;
        size_t near_torches = 0;
        for (uint32_t tile = 0; tile < TILES_X * TILES_Y; ++tile) {
          std::array<float, 3> low = {INFINITY, INFINITY, INFINITY};
          std::array<float, 3> high = {-INFINITY, -INFINITY, -INFINITY};
          for (uint32_t pixel = 0; pixel < TILE * TILE; ++pixel) {
            const Float4& at = places[(((size_t{tile / TILES_X} * TILE) + (pixel / TILE)) * WIDTH) + ((tile % TILES_X) * TILE) + (pixel % TILE)];
            if (!(at[3] > 0.f)) continue;
            const float growth = (4.f * (0.0029994224f + (at[3] * 0.001f))) + (((path_flags & START_PAST) != 0) ? 1.5f : 0.f);
            for (size_t axis = 0; axis < 3; ++axis) {
              low[axis] = std::fmin(low[axis], at[axis] - growth);
              high[axis] = std::fmax(high[axis], at[axis] + growth);
            }
          }
          uint32_t in_box = 0;
          for (uint32_t torch = 0; torch < TORCHES; ++torch) {
            float squared = 0.f;
            for (size_t axis = 0; axis < 3; ++axis) {
              const float away_by = lights[torch][axis] - std::fmin(std::fmax(lights[torch][axis], low[axis]), high[axis]);
              squared += away_by * away_by;
            }
            const float reach = lights[torch][3] * 1.001f;
            in_box += (squared <= reach * reach) ? 1 : 0;
          }
          near_torches += in_box;
          uint32_t first_slots = 0;
          std::memcpy(&first_slots, written[0].data() + (((size_t{HEIGHT + ((tile / TILES_X) * 2)} * WIDTH) + ((tile % TILES_X) * 4)) * 4), 4);
          tiles += ((first_slots & 0xFFu) != 0xFFu && in_box < TORCHES) ? 1 : 0;
        }
        *asked = static_cast<double>(near_torches) / (TILES_X * TILES_Y);
        return tiles;
      };
      constexpr const wchar_t* LIGHTS_FILE = L"rt_lights.hlsli";
      constexpr const char* NEAR_TEST = "if (dot(away, away) <= reach * reach) InterlockedOr(";
      std::array<char, MAX_PATH> before_folder = {};
      const DWORD before_length = GetEnvironmentVariableA("TW_RT_DI_BEFORE", before_folder.data(), static_cast<DWORD>(before_folder.size()));
      bool part36 = true;
      std::string lines;
      std::array<Written, 2> shipped_words;  // without a define, by the start
      const std::array<std::vector<std::wstring>, 4> BUILDS = {{{}, {L"TORCH_IRRADIANCE"}, {L"LIGHTS_DI"}, {L"LIGHTS_DI", L"TORCH_IRRADIANCE"}}};
      for (const std::vector<std::wstring>& defines : BUILDS) {
        const Shader shader = {.file = TORCH_BITS, .defines = defines};
        std::string name;
        for (const std::wstring& define : defines) name += std::string(define.begin(), define.end()) + " ";
        for (const uint32_t path_flags : {0u, START_PAST}) {
          Written now;
          Written every;
          CHECK(run(shader, path_flags, &now));
          CHECK(run(with_mutant(shader, LIGHTS_FILE, NEAR_TEST, "InterlockedOr("), path_flags, &every));
          const size_t other = others(now, every);
          double asked = 0.0;
          const size_t tiles = spared(now, path_flags, &asked);
          part36 = part36 && other == 0 && tiles >= 1000;
          lines += std::format("\n   {}{}: {} words other than with every torch asked (0); {} tiles with a torch and others left out (at least 1000), {:.2f} torches a tile in the box",
                               name, (path_flags != 0) ? "starts past hidden shapes" : "starts at the place", other, tiles, asked);
          if (before_length != 0 && before_length < before_folder.size()) {
            Shader earlier = shader;
            earlier.repository = before_folder.data();
            Written then;
            CHECK(run(earlier, path_flags, &then));
            lines += std::format("; {} other than the shader before", others(now, then));
          }
          // An older add-on's Torch and Fire Shadows from the Light Bounce (dlaa_bridge.h RT_LIGHT_RATIO): its shaders read a word without the
          // top bit as a share of light. The bit in every pixel's word, nothing else changed; but the DI pixels' 0 stays, dark by both ways to
          // read it. No list here is full, so every other word has the bit by itself: it is taken off them first (`own_top`).
          const bool di_pixels = std::ranges::find(defines, L"LIGHTS_DI") != defines.end();
          constexpr const wchar_t* PIXEL_FILE = L"rt_lights_pixel.hlsli";
          constexpr const char* WORD = "light_mask[id.xy] = lit | (((flags & LIGHT_RATIO) != 0u) ? 0x80000000u : 0u);";
          const Shader bare = with_mutant(shader, PIXEL_FILE, WORD, "light_mask[id.xy] = (lit & 0x7FFFFFFFu) | (((flags & LIGHT_RATIO) != 0u) ? 0x80000000u : 0u);");
          Written own_top;
          Written older;
          Written planted;
          CHECK(run(bare, path_flags, &own_top));
          CHECK(run(bare, path_flags, &older, 4194304u));
          CHECK(run(with_mutant(shader, PIXEL_FILE, WORD, "light_mask[id.xy] = lit & 0x7FFFFFFFu;"), path_flags, &planted, 4194304u));
          size_t without = 0;
          size_t dark = 0;
          for (size_t pixel = 0; pixel < size_t{WIDTH} * HEIGHT; ++pixel) {
            uint32_t word = 0;
            std::memcpy(&word, now[0].data() + (pixel * 4), 4);
            if (di_pixels && word == 0) {
              ++dark;
              continue;
            }
            std::memcpy(&word, own_top[0].data() + (pixel * 4), 4);
            without += ((word & 0x80000000u) == 0) ? 1 : 0;
            word |= 0x80000000u;
            std::memcpy(own_top[0].data() + (pixel * 4), &word, 4);
          }
          const size_t older_other = others(older, own_top);
          const size_t planted_other = others(planted, own_top);
          part36 = part36 && older_other == 0 && without > 1000 && planted_other == without && (!di_pixels || dark > 1000);
          lines += std::format("; an older add-on's: {} words other than these with the top bit (0), {} had none (over 1000), {} are 0 for RTXDI's light, mutant (the bit not set) {} other",
                               older_other, without, dark, planted_other);
          if (defines.empty()) shipped_words[(path_flags != 0) ? 1 : 0] = std::move(now);
        }
      }
      const size_t moved = others(shipped_words[0], shipped_words[1]);
      part36 = part36 && moved > 1000;
      lines += std::format("\n   the sheet changes {} words (over 1000)", moved);
      struct BoxFault {
        const char* what;
        const char* from;
        const char* to;
        bool by_start;  // the starts past the sheet must show it
      };
      constexpr std::array<BoxFault, 6> FAULTS = {{
          {"the box not grown to the rays' starts", "4.f * SurfaceOffset(StartDistance(start_place)) + (((path_flags & PATH_START_PAST) != 0u) ? START_PAST_REACH : 0.f)", "0.f", true},
          {"nine tenths of the reach", "place.w * 1.001f", "place.w * 0.9f", false},
          {"the second 64 torches not asked", "index + (pair * 64u)", "index", false},
          {"places below 0 out of order", "{ return bits ^ ((bits >> 31) & 0x7FFFFFFF); }", "{ return bits; }", false},
          {"a corner left out", "InterlockedMax(tile_high[0], high.x);", "", false},
          {"the first lane's place for the wave's", "WaveActiveMax(InOrder(asint(start_place.xyz + growth)))", "InOrder(asint(start_place.xyz + growth))", false},
      }};
      for (const BoxFault& fault : FAULTS) {
        std::array<size_t, 2> other = {};
        for (const uint32_t path_flags : {0u, START_PAST}) {
          const size_t start = (path_flags != 0) ? 1 : 0;
          Written found;
          CHECK(run(with_mutant(bits_shader, LIGHTS_FILE, fault.from, fault.to), path_flags, &found));
          other[start] = others(found, shipped_words[start]);
        }
        const bool caught = fault.by_start ? (other[1] > 0) : (other[0] + other[1] > 0);
        part36 = part36 && caught;
        lines += std::format("\n   mutant ({}): {} and {} words other{}", fault.what, other[0], other[1], caught ? "" : ": NOT CAUGHT");
      }
      std::printf("%s 36 the torches against their tile's box:%s\n", part36 ? "PASS" : "FAIL", lines.c_str());
      failures += part36 ? 0 : 1;
      previous.fill(0xFFFFFFFFu);
    }
    light_size = 0.1f;
    sun[1] = {camera[0], camera[1], camera[2], 1.f};
    fill(sun_texture.Get(), sun.data(), 16);
    fill(positions_texture.Get(), positions.data(), 16);
    fill(last_positions_texture.Get(), last_positions.data(), 16);
    CHECK(execute());
    staging.clear();
  }

  // 23. Its own surfaces, lights and lists; nothing runs after it.
  {
    CHECK(build_script.find("@('rt_di_shade', 'PATH_DI DI_PAIR', 'rt_di_shade_pair', 'RT_DI_SHADE_PAIR')") != std::string::npos
          && build_script.find("@('rt_di_shade', 'PATH_DI DI_PARTS', 'rt_di_shade_parts', 'RT_DI_SHADE_PARTS')") != std::string::npos);
    std::mt19937 draw(2412);
    std::vector<std::array<uint32_t, 4>> mixed(surface.size());
    for (auto& texel : mixed) {
      const uint32_t kind = draw();
      texel = {(surface[0][0] & 0x00FFFFFFu) | (draw() & 0xFF000000u), draw(), draw() & 0x00FFFFFFu, ((kind & 15) == 0) ? 0u : (((kind & 1) != 0) ? 1u : 3u)};
      if ((kind & 0x70) == 0) texel[1] &= 0xFF000000u;                                       // a black colour
      if ((kind & 0x700) == 0) texel[1] = (texel[1] & 0x00FFFFFFu) | (draw() % 4 << 24);     // a reflectance under 0.012
      if ((kind & 0xF000) == 0) texel[1] |= 0xFF000000u;                                     // a reflectance of 1
      if ((kind & 0x70000) == 0) texel[2] = 0u;
    }
    fill(surface_texture.Get(), mixed.data(), 16);
    fill(history_textures[0].Get(), zero_history.data(), 4);
    fill(history_textures[1].Get(), zero_history.data(), 4);
    scene_tlas = floor_scene.tlas.Get();
    light_total = LIGHTS;
    light_size = 0.1f;
    kinds = {};
    std::uniform_real_distribution<float> unit(0.f, 1.f);
    for (uint32_t light = 0; light < LIGHTS; ++light) {
      lights[light] = {unit(draw) * WIDTH * SPACING, 0.4f + unit(draw), unit(draw) * HEIGHT * SPACING, 4.f};
      colours[light] = {1.f + (9.f * unit(draw)), 1.f + (9.f * unit(draw)), 1.f + (9.f * unit(draw)), 1.f};
    }
    for (auto& tile_list : tile_lists) {
      const uint32_t first = draw() % LIGHTS;
      tile_list.clear();
      for (uint32_t light = 0; light < LIGHTS; ++light) {
        if ((light + first) % 3 != 0) tile_list.push_back(light);
      }
    }
    constexpr uint32_t PAIR_FRAME = FRAMES + 40;
    std::vector<RTXDI_PackedDIReservoir> initial, shaded;
    std::vector<uint8_t> slm, skin;
    CHECK(run(false, PAIR_FRAME, DI_NO_TEMPORAL, &initial, &shaded, &slm, &skin));
    const std::vector<uint8_t> origins = read_texture(origin_textures[1].Get(), 8);  // each ray origin less its position (DiParity 1: no path_flags)

    // Values the shipped build lights, off its light by over a step; the worst share; metres read and off; light or metres
    // where there is no reservoir; pixels of reflectance 1 with matte light (no colour shows it, a denoiser's blur does), and those
    // whose matte light is not Lambert's; reservoir bytes changed.
    struct Parts {
      size_t lit = 0, apart = 0, read = 0, far_off = 0, stray = 0, metal = 0, metal_off = 0;
      double worst = 0.0, worst_metres = 0.0;
      bool reservoirs_kept = false;
      [[nodiscard]] bool Right() const { return lit > 1000000 && apart == 0 && read > 1000 && far_off == 0 && stray == 0 && metal > 1000 && metal_off == 0 && reservoirs_kept; }
    };
    std::vector<uint8_t> lambert;  // the matte light where every material's is Lambert's [NV: RTXDI FullSample ShadingHelpers.hlsli:44]
    const auto judge = [&](const Shader& shader, Parts* found) {
      std::array<Pass, 1> pass;
      if (!make_pass(shader, &pass[0]) || !prepare(pass, false, PAIR_FRAME, DI_NO_TEMPORAL) || !dispatch(&pass[0])) return false;
      const std::array<std::vector<uint8_t>, 2> pair = {read_texture(pair_textures[0].Get(), 8), read_texture(pair_textures[1].Get(), 8)};
      const std::vector<uint8_t> after = read_buffer(reservoirs.Get(), arrays().shadingInputBufferIndex * array_bytes, array_bytes);
      found->reservoirs_kept = std::memcmp(after.data(), shaded.data(), array_bytes) == 0;
      std::vector<Float4> asked;
      std::vector<size_t> asked_pixels;
      for (size_t pixel = 0; pixel < mixed.size(); ++pixel) {
        const auto channel = [&](uint32_t word, uint32_t byte) { return static_cast<double>((mixed[pixel][word] >> (byte * 8)) & 0xFFu) / 255.0; };
        const uint32_t model = mixed[pixel][3];
        const RTXDI_PackedDIReservoir& reservoir = shaded[place(static_cast<uint32_t>(pixel % WIDTH), static_cast<uint32_t>(pixel / WIDTH))];
        const bool picked = (reservoir.lightData & 0x80000000u) != 0 && reservoir.weight > 0.f;
        const double metres = half(pair[0], (pixel * 4) + 3);
        if (metres != half(pair[1], (pixel * 4) + 3) || (!picked && metres != 0.0)) ++found->stray;
        if (model == 1 && channel(1, 3) == 1.0) {
          found->metal += (half(pair[0], pixel * 4) > 0.0) ? 1 : 0;
          found->metal_off += (std::memcmp(&pair[0][pixel * 8], &lambert[pixel * 8], 6) != 0) ? 1 : 0;
        }
        for (uint32_t rgb = 0; rgb < 3; ++rgb) {
          const double whole = half((model == 3) ? skin : slm, (pixel * 4) + rgb);
          const double matte_colour = (model == 3) ? channel(1, rgb) : (channel(1, rgb) * channel(1, rgb) * (1.0 - channel(1, 3)));
          const double shine_colour = std::max(0.01, (model == 3) ? channel(1, 3) : (channel(1, 3) * channel(2, rgb)));
          const double sum = (half(pair[0], (pixel * 4) + rgb) * matte_colour) + (half(pair[1], (pixel * 4) + rgb) * shine_colour);
          if (!picked && (half(pair[0], (pixel * 4) + rgb) != 0.0 || half(pair[1], (pixel * 4) + rgb) != 0.0)) ++found->stray;
          found->lit += (whole > 0.0) ? 1 : 0;
          const double step = std::exp2(std::floor(std::log2(std::max(whole, std::exp2(-14.0)))) - ((rgb == 2) ? 5.0 : 6.0));
          if (!(std::abs(sum - whole) <= step)) ++found->apart;
          if (whole > std::exp2(-14.0)) found->worst = std::max(found->worst, std::abs(sum - whole) / whole);
        }
        if (pixel % 2003 == 0 && picked && metres > 0.0) {
          asked.push_back({positions[pixel][0] + static_cast<float>(half(origins, pixel * 4)), positions[pixel][1] + static_cast<float>(half(origins, (pixel * 4) + 1)),
                           positions[pixel][2] + static_cast<float>(half(origins, (pixel * 4) + 2)), static_cast<float>(reservoir.uvData & 0xFFFFu) / 65535.f});
          asked.push_back({static_cast<float>(reservoir.lightData & 0x7FFFFFFFu), static_cast<float>(reservoir.uvData >> 16) / 65535.f, 0.f, 0.f});
          asked_pixels.push_back(pixel);
        }
      }
      if (tw_test::TranslatesAhead()) {  // no light was picked there: any place, for the probe's kernel
        asked.resize(2);
        asked_pixels = {0};
      }
      if (asked.empty()) {
        std::printf("23: no asked pixel has a light\n");
        return false;
      }
      std::vector<Float4> samples;
      if (!probe(probe_shader({L"PROBE_SPHERE"}), asked, RECONSTRUCTED, &samples)) return false;
      found->read = samples.size();
      for (size_t index = 0; index < samples.size(); ++index) {
        const std::array<float, 4>& position = positions[asked_pixels[index]];
        const double right = std::hypot(samples[index][0] - position[0], samples[index][1] - position[1], samples[index][2] - position[2]);
        const double off = std::abs(half(pair[0], (asked_pixels[index] * 4) + 3) - right);
        found->worst_metres = std::max(found->worst_metres, off);
        if (!(off <= std::max(0.001, std::exp2(std::floor(std::log2(right)) - 10.0)))) ++found->far_off;
      }
      return true;
    };
    // The same light's two parts as the addon gets them (DI_PARTS, dlaa_bridge.h RT_DI_PARTS): matte x the matte colour + shine is `slm` or `skin`
    // within a step; black surfaces, whose sum shows no matte light, have it all the same.
    const auto judge_parts = [&](const Shader& shader, bool right_wanted, const char* what) {
      std::array<Pass, 1> pass;
      if (!make_pass(shader, &pass[0]) || !prepare(pass, false, PAIR_FRAME, DI_NO_TEMPORAL) || !dispatch(&pass[0])) return false;
      const std::array<std::vector<uint8_t>, 2> handed = {read_texture(light_textures[0].Get(), 8), read_texture(light_textures[1].Get(), 8)};
      size_t lit = 0, apart = 0, black = 0;
      for (size_t pixel = 0; pixel < mixed.size(); ++pixel) {
        const auto channel = [&](uint32_t word, uint32_t byte) { return static_cast<double>((mixed[pixel][word] >> (byte * 8)) & 0xFFu) / 255.0; };
        const uint32_t model = mixed[pixel][3];
        for (uint32_t rgb = 0; rgb < 3; ++rgb) {
          const double whole = half((model == 3) ? skin : slm, (pixel * 4) + rgb);
          const double matte = half(handed[0], (pixel * 4) + rgb);
          const double matte_colour = (model == 3) ? channel(1, rgb) : (channel(1, rgb) * channel(1, rgb) * (1.0 - channel(1, 3)));
          lit += (whole > 0.0) ? 1 : 0;
          black += (matte > 0.0 && channel(1, rgb) == 0.0) ? 1 : 0;
          const double step = std::exp2(std::floor(std::log2(std::max(whole, std::exp2(-14.0)))) - ((rgb == 2) ? 5.0 : 6.0));
          apart += (std::abs((matte * matte_colour) + half(handed[1], (pixel * 4) + rgb) - whole) <= step) ? 0 : 1;
        }
      }
      const bool right = lit > 1000000 && apart == 0 && black > 1000;
      std::printf("%s 23 %s: %zu of %zu lit values off by over a step, %zu black ones with matte light\n", right == right_wanted ? "PASS" : "FAIL", what, apart, lit, black);
      failures += right == right_wanted ? 0 : 1;
      return true;
    };
    const Shader parts_shader = {.file = L"rt_di_shade.hlsl", .defines = {L"PATH_DI", L"DI_PARTS"}};
    CHECK(judge_parts(parts_shader, true, "the light in two parts for the addon"));
    CHECK(judge_parts(with_mutant(parts_shader, L"rt_di_shade.hlsl", "DiStoreParts(id.xy, matte, shine);", "DiStoreParts(id.xy, shine, matte);"), false, "mutant (the addon's two parts exchanged; must fail)"));
    const Shader pair_shader = {.file = L"rt_di_shade.hlsl", .defines = {L"PATH_DI", L"DI_PAIR"}};
    {
      std::array<Pass, 1> pass;
      CHECK(make_pass(with_mutant(pair_shader, L"tw_point_light.hlsli", "((reflectance < 1.f) ? (1.f - max(specular, reflectance)) / (1.f - reflectance) : 1.f)", "1.f"), &pass[0])
            && prepare(pass, false, PAIR_FRAME, DI_NO_TEMPORAL) && dispatch(&pass[0]));
      lambert = read_texture(pair_textures[0].Get(), 8);
    }
    Parts parts;
    CHECK(judge(pair_shader, &parts));
    const auto text = [](const Parts& found) {
      return std::format("{} of {} lit values off by over a step (the worst by {:.3f} %), {} of {} distances off (the worst by {:.2f} mm), {} pixels with something "
                         "where no light was picked, {} of reflectance 1 with matte light ({} not Lambert's), the reservoirs {}",
                         found.apart, found.lit, found.worst * 100.0, found.far_off, found.read, found.worst_metres * 1000.0, found.stray, found.metal, found.metal_off, found.reservoirs_kept ? "kept" : "CHANGED");
    };
    std::printf("%s 23 the light in two parts: %s\n", parts.Right() ? "PASS" : "FAIL", text(parts).c_str());
    failures += parts.Right() ? 0 : 1;
    struct PairMutant {
      const char* what;
      const wchar_t* file;
      const char* from;
      const char* to;
      bool (*caught)(const Parts& found);
    };
    constexpr auto LIGHT_APART = [](const Parts& found) { return found.apart > 0; };
    constexpr std::array<PairMutant, 6> MUTANTS = {{
        {"the metres to the lamp's centre", L"rt_di_shade.hlsl", "distance(surface.position, light_sample.position)", "distance(surface.position, lights[light_sample.light].xyz)", [](const Parts& found) { return found.far_off > 0; }},
        {"no floor under F0", L"tw_point_light.hlsli", "return max(0.01f, (surface.model", "return max(0.f, (surface.model", LIGHT_APART},
        {"no division by 1 - reflectance", L"tw_point_light.hlsli", "(1.f - max(specular, reflectance)) / (1.f - reflectance)", "(1.f - max(specular, reflectance))", LIGHT_APART},
        {"no matte light at reflectance 1", L"tw_point_light.hlsli", "/ (1.f - reflectance) : 1.f)", "/ (1.f - reflectance) : 0.f)", [](const Parts& found) { return found.metal == 0; }},
        {"half the matte light at reflectance 1", L"tw_point_light.hlsli", "/ (1.f - reflectance) : 1.f)", "/ (1.f - reflectance) : 0.5f)", [](const Parts& found) { return found.apart == 0 && found.metal > 1000 && found.metal_off > 1000; }},
        {"the matte light without the weight", L"rt_di_surface.hlsli", "DiKept(matte * weight)", "DiKept(matte)", LIGHT_APART},
    }};
    for (const PairMutant& mutant : MUTANTS) {
      Parts found;
      CHECK(judge(with_mutant(pair_shader, mutant.file, mutant.from, mutant.to), &found));
      const bool caught = mutant.caught(found);
      std::printf("%s 23 mutant (%s; must fail): %s\n", caught ? "PASS" : "FAIL", mutant.what, text(found).c_str());
      failures += caught ? 0 : 1;
    }

    // Real torches in the battle fog (rt_battle_fog.hlsli's texels), a twentieth of the light by their reach: no pair value may pass 65504 at an
    // F0 of 0.01, and a colour under 1 / 255 with the scale would give no light at all (torch_falloff.hlsli TorchGivesLight). The metres and
    // Lambert's light are not judged: a real torch's ray starts elsewhere, and `lambert` has no fog.
    std::ranges::fill(kinds, 0x08080808u);  // RT_LIGHT_REAL, a byte a light
    for (auto& light : lights) light[3] = 0.9f;
    auto foggy = sun;
    foggy[10] = {0.f, 0.f, 0.f, 100.f};
    foggy[11] = {0.5f, 0.02f, 0.f, 0.9f};
    foggy[12] = {1.f, 0.f, 1.f, 2.f};
    fill(sun_texture.Get(), foggy.data(), 16);
    CHECK(run(false, PAIR_FRAME, DI_NO_TEMPORAL, &initial, &shaded, &slm, &skin));
    constexpr const char* FOG = "weight * TorchFogLeft(torch.real, light_sample.position, surface.position)";
    for (const bool without : {false, true}) {
      Parts found;
      CHECK(judge(without ? with_mutant(pair_shader, L"rt_di_shade.hlsl", FOG, "weight") : pair_shader, &found));
      const bool right = found.lit > 1000000 && found.stray == 0 && (without ? found.apart > 0 : found.apart == 0);
      std::printf("%s 23 %s: %s\n", right ? "PASS" : "FAIL", without ? "mutant (real torches, the parts without the fog; must fail)" : "real torches in the battle fog", text(found).c_str());
      failures += right ? 0 : 1;
    }
    CHECK(judge_parts(parts_shader, true, "real torches' light in two parts for the addon"));
    CHECK(judge_parts(with_mutant(parts_shader, L"rt_di_shade.hlsl", "        shine *= reaching;", ""), false, "mutant (the addon's shine without the weight and the fog; must fail)"));
    fill(sun_texture.Get(), sun.data(), 16);
    kinds = {};
  }
  if (ComPtr<ID3D12InfoQueue> messages; checked) {
    CHECK(SUCCEEDED(device.As(&messages)));
    std::map<std::string, uint32_t> errors;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages->GetMessage(index, nullptr, &size);
      std::vector<std::byte> bytes(size);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
      if (SUCCEEDED(messages->GetMessage(index, message, &size)) && message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR) {
        ++errors[std::string(message->pDescription, std::min<size_t>(message->DescriptionByteLength, 300))];
      }
    }
    std::printf("%s Direct3D's checks: %zu kinds of errors\n", errors.empty() ? "PASS" : "FAIL", errors.size());
    for (const auto& [text, times] : errors) std::printf("  %u times: %s\n", times, text.c_str());
    failures += errors.empty() ? 0 : 1;
  }
  std::printf("%s%s\n", failures == 0 ? "ALL PASSED" : "FAILED", only == "rest" ? " (without parts 39 to 42, 44, 46 and 47)" : "");
  return tw_test::AtTheEnd((failures == 0) ? 0 : 1);
}
