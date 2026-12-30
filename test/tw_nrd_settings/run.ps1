# The settings the helper hands NVIDIA's NRD against NRD-Sample's (tests.cpp): dlaa_helper/nrd_d3d12.hpp as it is must
# pass; then each of $mutants, one changed copy of the header a row, must fail in that row. No NRD.lib (stubs), no pass
# runs, but the device is the graphics card's: a shared ticket of tools/tw's GPU lock around the runs (-NoLock: the caller
# holds it). amd64.
# -Out: the test programs' folder (default: testbin\tw_nrd_settings\<worktree>).
# -CompileOnly / -NoCompile: the programs alone (inside build_lock), then the runs.
# -Nrd: NRD's Include folder. -Sample: a clone of NVIDIA-RTX/NRD-Sample holding $sampleCommit and $sandboxCommit: the lines the test's
# numbers come from are looked up in it ('' or no such folder: said, not checked).
param([string]$Nrd = '', [string]$Sample = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nvsdk\newest_1221\NRD-Sample_1222'),
      [string]$Lock = '', [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile, [string]$Out = '')
# build_cache: side by side
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$sampleCommit = 'a4f1be9'
$sandboxCommit = '9262280'  # the occlusion signals' settings, which main no longer has
$header = Join-Path $root 'src\games\twattila\dlaa_helper\nrd_d3d12.hpp'
if ($Nrd -eq '') { $Nrd = Join-Path $root 'build\downloads\nrd\NRD_94d2fa2_mix\Include' }

# NVIDIA's lines, so a newer sample that changed one of them is seen.
$lines = @(
  'constexpr float ACCUMULATION_TIME = 0.33f;'
  'constexpr int32_t MAX_HISTORY_FRAME_NUM = (int32_t)std::min(60u,'
  'return 4.0f * m_Scene.aabb.GetRadius();'
  'defaults.fastHistoryClampingSigmaScale = 1.5f;'
  'settings.lobeAngleFraction *= 1.333f;'
  'm_FramesSinceHistoryReset++;'
  'float fps = 1000.0f / m_Timer.GetVerySmoothedFrameTime();'
  'fps = min(fps, 121.0f);'
  'min(max(nrd::GetMaxAccumulatedFrameNum(ACCUMULATION_TIME, fps), 1u), m_FramesSinceHistoryReset);'
  'm_Settings.maxAccumulatedFrameNum = min(maxAccumulatedFrameNum, MAX_HISTORY_FRAME_NUM);'
  'm_Settings.maxFastAccumulatedFrameNum = m_Settings.maxAccumulatedFrameNum / 5;'
  'm_ReblurSettings.maxStabilizedFrameNum = m_Settings.maxAccumulatedFrameNum;'
  'nrd::GetMaxAccumulatedFrameNum(nrd::SIGMA_DEFAULT_ACCUMULATION_TIME, fps);'
  'm_SigmaSettings.maxStabilizedFrameNum = min(maxSigmaStabilizedFrames, nrd::SIGMA_MAX_HISTORY_FRAME_NUM);'
  'commonSettings.motionVectorScale[0] = 1.0f / float(rectW);'
  'commonSettings.rectSizePrev[0] = (uint16_t)(m_RenderResolution.x * m_SettingsPrev.resolutionScale + 0.5f);'
  'commonSettings.denoisingRange = GetDenoisingRange();'
  'commonSettings.disocclusionThreshold = 0.01f;'
  'commonSettings.disocclusionThresholdAlternate = 0.1f;'
  'commonSettings.motionVectorScale[2] = 1.0f;'
  'defaults.checkerboardMode = nrd::CheckerboardMode::OFF;'
  'commonSettings.strandMaterialID = MATERIAL_ID_HAIR;'
  'commonSettings.strandThickness = PT_STRAND_THICKNESS * m_Settings.meterToUnitsMultiplier;'
  'defaults.minMaterialForDiffuse = MATERIAL_ID_DEFAULT;'
  'defaults.minMaterialForSpecular = MATERIAL_ID_METAL;'
  'm_FramesSinceHistoryReset == 0 ? nrd::AccumulationMode::CLEAR_AND_RESTART : nrd::AccumulationMode::CONTINUE;'
  'hitDistanceParameters.A = m_Settings.hitDistScale * m_Settings.meterToUnitsMultiplier;'
)
$sandboxLines = @(
  'constexpr float ACCUMULATION_TIME = 0.5f;'
  'defaults.historyFixFrameNum = 2;'
  'defaults.fastHistoryClampingSigmaScale = 1.1f;'
  'defaults.minBlurRadius = 5.0f;'
  'defaults.lobeAngleFraction = 0.5f;'
)
if ($Sample -ne '' -and (Test-Path -LiteralPath $Sample)) {
  foreach ($said in @(@($sampleCommit, $lines), @($sandboxCommit, $sandboxLines))) {
    $source = (& git -C $Sample show "$($said[0]):Source/NRDSample.cpp") -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "NRD-Sample $($said[0]) is not in $Sample" }
    foreach ($line in $said[1]) { if (-not $source.Contains($line)) { throw "NRD-Sample $($said[0]) does not say: $line" } }
    "NRD-Sample $($said[0]): $($said[1].Count) lines found"
  }
} else {
  "No NRD-Sample clone at '$Sample': its lines are not checked."
}

# The row that must fail, what the header says, what the mutant says.
$mutants = @(
  @('cameraJitter_x', '-((x_shear * 0.5f)', '-((-x_shear * 0.5f)'),
  @('cameraJitter_y', '((y_shear * 0.5f)', '((-y_shear * 0.5f)'),
  @('cameraJitter_x', 'drawn_jitter[0]) * static_cast<float>(width)', 'drawn_jitter[0])'),
  @('named.cameraJitter_x', '(x_shear * 0.5f) + drawn_jitter[0]', '(x_shear * 0.5f) + 0.f'),  # before R-2633: the rows' alone
  @('named.cameraJitter_y', '(y_shear * 0.5f) - drawn_jitter[1]', '(y_shear * 0.5f) - 0.f'),
  @('named.cameraJitter_x', '(x_shear * 0.5f) + drawn_jitter[0]', '(x_shear * 0.5f) - drawn_jitter[0]'),
  @('named.cameraJitter_y', '(y_shear * 0.5f) - drawn_jitter[1]', '(y_shear * 0.5f) + drawn_jitter[1]'),
  @('named.cameraJitterPrev_x', 'last_view_ = view;', 'view.jitter = {}; last_view_ = view;'),
  @('cameraJitterPrev_x', '= before.jitter[0]', '= (last == nullptr) ? view.jitter[0] : -before.jitter[0]'),
  @('cameraJitterPrev_y', '= before.jitter[1]', '= view.jitter[1]'),
  @('matrices', '0.f, y_scale, 0.f, 0.f,', '0.f, x_scale, 0.f, 0.f,'),
  @('matricesPrev', 'before.view_to_clip.data()', 'view.view_to_clip.data()'),
  @('matricesPrev', '= before.world_to_view;', '= view.world_to_view;'),
  @('common.motionVectorScale', '1.f / static_cast<float>(std::max(frame.rect[0], 1u))', '1.f'),
  @('common.motionVectorScale', '(frame.screen_motion && frame.motion_depth) ? 1.f : 0.f', '0.f'),  # before R-2381: 2D motion
  @('common.motionVectorScale', '(frame.screen_motion && frame.motion_depth) ? 1.f : 0.f', '(frame.screen_motion && frame.motion_depth) ? -1.f : 0.f'),
  @('common.motionVectorScale', '               .motion_depth = motion_depth,', ''),  # the helper forgets to hand it on
  @('flat.motionVectorScale', '(frame.screen_motion && frame.motion_depth) ? 1.f : 0.f', 'frame.screen_motion ? 1.f : 0.f'),
  @('still.motionVectorScale', '(frame.screen_motion && frame.motion_depth) ? 1.f : 0.f', 'frame.motion_depth ? 1.f : 0.f'),
  @('common.isMotionVectorInWorldSpace', 'common->isMotionVectorInWorldSpace = !frame.screen_motion;', 'common->isMotionVectorInWorldSpace = true;'),
  @('common.resourceSize', 'common->resourceSize[axis] = static_cast<uint16_t>(frame.textures[axis]);', 'common->resourceSize[axis] = static_cast<uint16_t>(frame.rect[axis]);'),
  @('common.resourceSizePrev', 'common->resourceSizePrev[axis] = static_cast<uint16_t>(frame.textures[axis]);', 'common->resourceSizePrev[axis] = static_cast<uint16_t>(frame.rect[axis]);'),
  @('common.rectSize', 'common->rectSize[axis] = static_cast<uint16_t>(frame.rect[axis]);', 'common->rectSize[axis] = static_cast<uint16_t>(frame.textures[axis]);'),
  @('common.rectSizePrev', 'first ? width : last_width_,', 'width,'),
  @('common.viewZScale', 'common->frameIndex = frame.index;', 'common->frameIndex = frame.index; common->viewZScale = 0.1f;'),
  @('common.denoisingRange', 'common->denoisingRange = frame.denoising_range;', ''),
  @('common.disocclusionThreshold', 'common->frameIndex = frame.index;', 'common->frameIndex = frame.index; common->disocclusionThreshold = 0.02f;'),
  @('common.strandMaterialID', 'common->strandMaterialID = NRD_STRAND_MATERIAL;', ''),
  @('common.strandThickness', 'NRD_STRAND_METRES * frame.units_per_metre', 'NRD_STRAND_METRES'),  # the campaign's units
  @('common.isDisocclusionThresholdMixAvailable', 'common.isDisocclusionThresholdMixAvailable = threshold_mix != nullptr;', 'common.isDisocclusionThresholdMixAvailable = true;'),  # Nrd12::Run's own line too
  @('common.splitScreen', 'common->frameIndex = frame.index;', 'common->frameIndex = frame.index; common->splitScreen = 0.5f;'),
  @('common.frameIndex', '.index = frame,', '.index = runs_,'),  # a counter of its own
  @('common.isHistoryConfidenceAvailable', 'common.isHistoryConfidenceAvailable = confident;', 'common.isHistoryConfidenceAvailable = true;'),  # Nrd12::Run's own line, behind NrdCommon
  @('common.enableValidation', 'common->frameIndex = frame.index;', 'common->frameIndex = frame.index; common->enableValidation = true;'),
  @('settings_reach_NRD', 'nrd::SetDenoiserSettings(*instance_, IDENTIFIER, settings)', 'nrd::SetDenoiserSettings(*instance_, IDENTIFIER, std::array<nrd::ReblurSettings, 1>{}.data())'),
  @('common.accumulationMode', '.last_frame = last_frame_}, frame, restart)', '.last_frame = last_frame_}, frame, restart || last_width_ != 2560)'),
  @('size_change_continues', '.last_frame = last_frame_}, frame, restart)', '.last_frame = last_frame_}, frame, restart || last_width_ == 2560)'),
  @('fps', ', 121.f)', ', 1000.f)'),
  @('fixed_fps', '(fixed_frame_ms > 0.f) ? fixed_frame_ms : clock.SmoothedMs()', 'clock.SmoothedMs()'),
  @('clock', 'SMOOTHED_SECONDS = 0.2f', 'SMOOTHED_SECONDS = 1.f'),
  @('clock', 'if (started_ && frame == last_frame_) return;', ''),
  @('clock_gap', 'if (started_ && frame == last_frame_ + 1) {', 'if (started_) {'),
  @('frames_since_reset', 'run.since_reset + 1 : 0u', 'run.since_reset + 2 : 0u'),
  @('reset_first', 'run.frames != 0 && !restart', '!restart'),
  @('reset_restart', '!restart && follows', 'follows'),
  @('reset_gap', '&& follows)', ')'),
  @('reset_same_frame', "#else`n  const bool follows = (frame == run.last_frame + 1);", "#else`n  const bool follows = (frame == run.last_frame + 1 || frame == run.last_frame);"),
  @('reset_first_mode', '(frame.since_reset == 0) ? nrd::AccumulationMode::CLEAR_AND_RESTART', '(frame.since_reset == 0) ? nrd::AccumulationMode::RESTART'),
  @('continues', 'frames_since_reset_ = frames_since_reset;', ''),
  @('radiance.maxAccumulatedFrameNum', 'NRD_LIGHT_SECONDS = 0.33f', 'NRD_LIGHT_SECONDS = 0.5f'),
  @('occlusion.maxAccumulatedFrameNum', 'NRD_OCCLUSION_SECONDS = 0.5f', 'NRD_OCCLUSION_SECONDS = 0.33f'),
  @('occlusion.maxAccumulatedFrameNum', 'NRD_MAX_FRAMES = 60', 'NRD_MAX_FRAMES = 63'),
  @('radiance.maxAccumulatedFrameNum', '1u), frames_since_reset, NRD_MAX_FRAMES', '1u), NRD_MAX_FRAMES'),
  @('occlusion.maxAccumulatedFrameNum', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.maxAccumulatedFrameNum = 30;'),
  @('one_frame_at_least', '1u), frames_since_reset', '0u), frames_since_reset'),
  @('radiance.maxFastAccumulatedFrameNum', 'frames / 5', 'frames / 6'),
  @('occlusion.maxFastAccumulatedFrameNum', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.maxFastAccumulatedFrameNum = 6;'),
  @('radiance.maxStabilizedFrameNum', "      .maxStabilizedFrameNum = frames,`n", ''),
  @('occlusion.maxStabilizedFrameNum', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.maxStabilizedFrameNum = 63;'),
  @('radiance.hitDistanceParameters.A', 'NRD_HIT_DISTANCE_METRES = 3.f', 'NRD_HIT_DISTANCE_METRES = 1.f'),
  @('occlusion.hitDistanceParameters.A', "NRD_HIT_DISTANCE_METRES * units_per_metre},`n      .antilagSettings", "NRD_HIT_DISTANCE_METRES},`n      .antilagSettings"),
  @('radiance.hitDistanceParameters.B', "NRD_HIT_DISTANCE_METRES * units_per_metre},`n      .antilagSettings", "NRD_HIT_DISTANCE_METRES * units_per_metre, .B = 0.f},`n      .antilagSettings"),
  @('occlusion.hitDistanceParameters.B', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.hitDistanceParameters.B = 0.f;'),
  @('radiance.hitDistanceParameters.C', "NRD_HIT_DISTANCE_METRES * units_per_metre},`n      .antilagSettings", "NRD_HIT_DISTANCE_METRES * units_per_metre, .C = 1.f},`n      .antilagSettings"),
  @('occlusion.hitDistanceParameters.C', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.hitDistanceParameters.C = 1.f;'),
  @('radiance.enableAntiFirefly', '.fastHistoryClampingSigmaScale = 1.5f,', '.fastHistoryClampingSigmaScale = 1.5f, .enableAntiFirefly = false,'),
  @('occlusion.enableAntiFirefly', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.enableAntiFirefly = false;'),
  @('radiance.checkerboardMode', '.checkerboardMode = checkerboard,', '.checkerboardMode = nrd::CheckerboardMode::WHITE,'),
  @('occlusion.checkerboardMode', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.checkerboardMode = nrd::CheckerboardMode::WHITE;'),
  @('radiance.hitDistanceReconstructionMode', '.fastHistoryClampingSigmaScale = 1.5f,', '.fastHistoryClampingSigmaScale = 1.5f, .hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3,'),
  @('occlusion.hitDistanceReconstructionMode', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3;'),
  @('radiance.maxBlurRadius', '.fastHistoryClampingSigmaScale = 1.5f,', '.fastHistoryClampingSigmaScale = 1.5f, .maxBlurRadius = 20.f,'),
  @('occlusion.diffusePrepassBlurRadius', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.diffusePrepassBlurRadius = 0.f;'),
  @('radiance.fastHistoryClampingSigmaScale', 'fastHistoryClampingSigmaScale = 1.5f', 'fastHistoryClampingSigmaScale = 2.f'),
  @('occlusion.fastHistoryClampingSigmaScale', 'fastHistoryClampingSigmaScale = 1.1f', 'fastHistoryClampingSigmaScale = 1.5f'),
  @('radiance.historyFixFrameNum', '.fastHistoryClampingSigmaScale = 1.5f,', '.historyFixFrameNum = 2, .fastHistoryClampingSigmaScale = 1.5f,'),
  @('occlusion.historyFixFrameNum', 'settings.historyFixFrameNum = 2;', ''),
  @('radiance.minBlurRadius', '.fastHistoryClampingSigmaScale = 1.5f,', '.fastHistoryClampingSigmaScale = 1.5f, .minBlurRadius = 5.f,'),
  @('occlusion.minBlurRadius', 'settings.minBlurRadius = 5.f;', ''),
  @('radiance.lobeAngleFraction', 'nrd::ReblurSettings{}.lobeAngleFraction * lobe_factor', '0.5f * lobe_factor'),
  @('resolved.lobeAngleFraction', 'NRD_RESOLVED_LOBE_FACTOR = 1.333f', 'NRD_RESOLVED_LOBE_FACTOR = 1.f'),
  @('occlusion.lobeAngleFraction', 'settings.lobeAngleFraction = 0.5f;', ''),
  @('sigma.maxStabilizedFrameNum', 'nrd::SIGMA_DEFAULT_ACCUMULATION_TIME', '0.05f'),
  @('sigma.maxStabilizedFrameNum', 'nrd::SIGMA_MAX_HISTORY_FRAME_NUM', '5u'),
  @('sigma.lightDirection', '{toward_sun[0], toward_sun[1], toward_sun[2]}', '{-toward_sun[0], -toward_sun[1], -toward_sun[2]}'),
  @('sigma.planeDistanceSensitivity', '.lightDirection = {toward_sun[0], toward_sun[1], toward_sun[2]},', '.lightDirection = {toward_sun[0], toward_sun[1], toward_sun[2]}, .planeDistanceSensitivity = 0.05f,'),
  @('sigma.checkerboardMode', 'nrd::SIGMA_MAX_HISTORY_FRAME_NUM) : 0u),', 'nrd::SIGMA_MAX_HISTORY_FRAME_NUM) : 0u), .checkerboardMode = nrd::CheckerboardMode::WHITE,'),
  @('occlusion.convergenceSettings.b', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.convergenceSettings.b = 1.f;'),
  @('occlusion.minHitDistanceWeight', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.minHitDistanceWeight = 0.2f;'),
  @('occlusion.fireflySuppressorMinRelativeScale', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.fireflySuppressorMinRelativeScale = 3.f;'),
  @('occlusion.returnHistoryLengthInsteadOfOcclusion', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.returnHistoryLengthInsteadOfOcclusion = true;'),
  @('occlusion.responsiveAccumulationSettings.roughnessThreshold', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.responsiveAccumulationSettings.roughnessThreshold = 0.5f;'),
  @('occlusion.usePrepassOnlyForSpecularMotionEstimation', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.usePrepassOnlyForSpecularMotionEstimation = true;'),
  @('occlusion.antilagSettings.luminanceSigmaScale', 'settings.historyFixFrameNum = 2;', 'settings.historyFixFrameNum = 2; settings.antilagSettings.luminanceSigmaScale = 2.f;'),
  @('radiance.convergenceSettings.s', '.maxAccumulatedFrameNum = frames,', '.convergenceSettings = {.s = 2.f, .b = 1.f}, .maxAccumulatedFrameNum = frames,'),
  @('radiance.responsiveAccumulationSettings.roughnessThreshold', '.maxAccumulatedFrameNum = frames,', '.responsiveAccumulationSettings = {.roughnessThreshold = 0.5f}, .maxAccumulatedFrameNum = frames,'),
  @('radiance.antilagSettings.luminanceSigmaScale', 'quarter ? NRD_QUARTER_SIGMA_SCALE : nrd::ReblurAntilagSettings{}.luminanceSigmaScale', 'NRD_QUARTER_SIGMA_SCALE'),
  @('radiance.antilagSettings.luminanceSigmaScale', 'NRD_QUARTER_SIGMA_SCALE = 4.f', 'NRD_QUARTER_SIGMA_SCALE = 2.f'),
  @('radiance.minMaterialForDiffuse', "wide one.`n      .minMaterialForDiffuse = 0.f,", "wide one.`n"),  # the library's 4: a soldier passes as grass
  @('radiance.minMaterialForSpecular', ".minMaterialForSpecular = NRD_STRAND_MATERIAL,`n      .checkerboardMode", ".minMaterialForSpecular = 1.f,`n      .checkerboardMode"),
  @('radiance.fireflySuppressorMinRelativeScale', "wide one.`n", "wide one.`n      .fireflySuppressorMinRelativeScale = 3.f,`n"),
  @('radiance.hitDistanceParameters.A', "NRD_HIT_DISTANCE_METRES * units_per_metre},`n      .antilagSettings", "NRD_HIT_DISTANCE_METRES},`n      .antilagSettings"),
  @('common.motionVectorBias', 'common->frameIndex = frame.index;', 'common->frameIndex = frame.index; common->motionVectorBias[0] = 0.01f;'),
  @('common.timeDeltaBetweenFrames', 'common->timeDeltaBetweenFrames = frame.fixed_ms;', 'common->timeDeltaBetweenFrames = 16.f;'),
  @('common.disocclusionThresholdAlternate', 'common->disocclusionThresholdAlternate = 0.1f;', ''),
  @('first.worldToViewMatrixPrev', '= before.world_to_view;', '= ((last == nullptr) ? NrdView{} : before).world_to_view;'),
  @('first.viewToClipMatrixPrev', 'before.view_to_clip.data()', '((last == nullptr) ? NrdView{} : before).view_to_clip.data()'),
  @('first.cameraJitterPrev', '= before.jitter[0]', '= ((last == nullptr) ? NrdView{} : before).jitter[0]'),
  @('first.rectSizePrev', 'first ? width : last_width_,', 'last_width_,'),
  @('still.isMotionVectorInWorldSpace', 'common->isMotionVectorInWorldSpace = !frame.screen_motion;', 'common->isMotionVectorInWorldSpace = false;'),
  @('still.motionVectorScale', 'frame.screen_motion ? 1.f / static_cast<float>(std::max(frame.rect[0], 1u)) : 0.f', '1.f / static_cast<float>(std::max(frame.rect[0], 1u))'),
  @('still.denoisingRange', 'NRD_DENOISING_RANGE = 1.0000831e6f', 'NRD_DENOISING_RANGE = 100.f'),
  @('still.denoisingRange', 'NRD_DENOISING_RANGE = 1.0000831e6f', 'NRD_DENOISING_RANGE = 2.0e7f'),
  @('restored_since', 'frames_since_reset_ = std::max(kept.frame_index, 1u) - 1;', 'frames_since_reset_ = 0;'),
  @('restored.worldToViewMatrixPrev', '.world_to_view = kept.last_world_to_view, ', ''),
  @('restored.worldToViewMatrixPrev', ', .eye = kept.last_eye', ''),
  # The eye's.
  @('eyed.matricesPrev', 'eye != before.eye', 'false'),
  @('eyed.matricesPrev', 'double{eye[axis]} - double{before.eye[axis]}', 'double{before.eye[axis]} - double{eye[axis]}'),
  @('J2e', '(x_shear * 0.5f) + drawn_jitter[0]', '(x_shear * 0.5f) + 0.f'),
  @('J2e', '(x_shear * 0.5f) + drawn_jitter[0]', '(x_shear * 0.5f) - drawn_jitter[0]'),
  # The pair's (R-2412).
  @('resampled.maxAccumulatedFrameNum', '(0.334f * fps)', '(NRD_OCCLUSION_SECONDS * fps)'),  # a longer history
  @('resampled.maxAccumulatedFrameNum', '+ 0.5f), 40u)', '+ 0.5f), 63u)'),
  @('resampled.maxFastAccumulatedFrameNum', 'std::max(history / 6, 2u)', 'history / 6'),
  @('resampled.maxFastAccumulatedFrameNum', 'std::max(history / 6, 2u)', 'std::max(history / 5, 2u)'),
  @('resampled.maxStabilizedFrameNum', "      .maxStabilizedFrameNum = history,`n", ''),
  @('resampled.hitDistanceReconstructionMode', "      .hitDistanceReconstructionMode = nrd::HitDistanceReconstructionMode::AREA_3X3,`n", ''),
  @('resampled.minMaterialForDiffuse', '.minMaterialForDiffuse = 0.f,  // the same guides: as above', ''),
  @('resampled.minMaterialForSpecular', ".minMaterialForSpecular = NRD_STRAND_MATERIAL,`n      .hit", '.hit'),
  @('resampled.enableAntiFirefly', '.enableAntiFirefly = true,', '.enableAntiFirefly = false,'),
  @('resampled.hitDistanceParameters.A', "units_per_metre},`n      .maxAccumulatedFrameNum", "1.f},`n      .maxAccumulatedFrameNum"),
  @('resampled.fastHistoryClampingSigmaScale', '.enableAntiFirefly = true,', '.fastHistoryClampingSigmaScale = 1.5f, .enableAntiFirefly = true,')
)

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($Out -ne '') { $Out } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nrd_settings') (Split-Path -Leaf $root) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
# The recorder's Saved / Restore too (build.ps1 writes this file for the builds that hold them).
Set-Content -LiteralPath (Join-Path $testBuild 'rt_recorder_build.h') -Value '#pragma once' -Encoding ascii
# The helper's header and the settings it takes in, one text for the mutants.
$between = "`n//// nrd_d3d12.hpp`n"
$text = [IO.File]::ReadAllText((Join-Path $root 'src\games\twattila\nrd_settings.hpp')).Replace("`r`n", "`n") + $between + [IO.File]::ReadAllText($header).Replace("`r`n", "`n")

# The test over `source` as the two headers, in a folder of their own as they lie in the tree, as `name`.exe.
function Build-Header([string]$source, [string]$name) {
  $copy = Join-Path $testBuild $name
  $helperCopy = Join-Path $copy 'dlaa_helper'
  New-Item -ItemType Directory -Force -Path $helperCopy | Out-Null
  $settings, $helper = $source.Split([string[]]@($between), [StringSplitOptions]::None)
  [IO.File]::WriteAllText((Join-Path $copy 'nrd_settings.hpp'), $settings)
  [IO.File]::WriteAllText((Join-Path $helperCopy 'nrd_d3d12.hpp'), $helper)
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /Od /MT /DNOMINMAX -I $helperCopy -I $testBuild -I (Split-Path $header) -I (Split-Path $PSScriptRoot) "-imsvc$Nrd" "$PSScriptRoot\tests.cpp" "/Fe:$name.exe" /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'NRD settings test compile failed' }
}

if (-not $NoCompile) {
  Build-Header $text 'nrd_settings'
  for ($i = 0; $i -lt $mutants.Count; ++$i) {
    $row, $before, $after = $mutants[$i]
    if ($text.Split([string[]]@($before), [StringSplitOptions]::None).Count -ne 2) { throw "$row`: the header must say once: $before" }
    Build-Header $text.Replace($before, $after) "mutant_$i"
  }
}
if ($CompileOnly) { return }

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The runs under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_nrd_settings (GPU device)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1 -Lock $Lock
} else {
  "No $lockModule`: the runs without the lock."
}
try {
  & (Join-Path $testBuild 'nrd_settings.exe')
  if ($LASTEXITCODE -ne 0) { throw 'NRD settings test failed' }
  $missed = 0
  for ($i = 0; $i -lt $mutants.Count; ++$i) {
    $row, $before, $after = $mutants[$i]
    $said = @(& (Join-Path $testBuild "mutant_$i.exe"))
    $caught = $LASTEXITCODE -eq 1 -and @($said | Where-Object { $_.StartsWith("FAIL ${row}:") }).Count -eq 1
    if (-not $caught) {
      ++$missed
      "MUTANT NOT CAUGHT by $row`: $before -> $after"
      $said
    }
  }
  "$($mutants.Count) mutants, $missed not caught by their row"
  if ($missed -ne 0) { throw 'NRD settings: a mutant passed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
# The last mutant ended the exe with 1.
$global:LASTEXITCODE = 0
