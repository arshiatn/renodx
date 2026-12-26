#ifndef BEND_SSS_GPU_H
#define BEND_SSS_GPU_H

// Bend Studio's screen-space shadows as shipped in Total War: SHOGUN 2's shaders.pack (bend_sss_gpu.h), Modified by
// RenoDX (search "RenoDX"). The render scale: the game builds the light coordinate and the dispatches for the full-size
// screen, the DLSS addon draws the depth into its top-left render scale part. The rays stay in full-size pixels (the
// same shadow length on screen as at full size), read the depth in the rendered part and write each rendered pixel
// once. At full size the same as the game's. The block skip (BEND_SSS_BLOCK_SKIP) and the FarFade skip: the main loop
// leaves out blocks of samples that cannot reach the shadow window (rays of BlockSkipQuads quads and more), and pixels
// FarFade fades fully leave out the loops, with Bend's result to the bit. One writer a pixel in a dispatch (R-621,
// UniqueWrites): a pixel two converging waves of one dispatch wrote in any order on a GPU is its ring's first writer's.
// Modified (O-SS5 11-26, grid 11-26): built with BEND_SSS_SCREEN_STEPS (the
// *_steps shaders, the hosts' below 100% render scale) and ScreenStep below 1, the samples are screen pixels between the
// rendered depth's texels (GridValue), so the shadows match 100%'s at every render scale; the group works out each
// sample position along its ray once into groupshared (the grid pass) and Bend's loops read those slots (apd_ O2,
// round_notes designs\sss_aprime_cheaper.md 3: 2-3x cheaper than every lane's own, G1); without it Bend's loops as they
// were (100%, Shogun 2: the same code and cost, fx8_ G1: the steps' path in Bend's loops cost +58% at 100%).

// Copyright 2023 Sony Interactive Entertainment.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// If you have feedback, or found this code useful, we'd love to hear from you.
// https://www.bendstudio.com
// https://www.twitter.com/bendstudio
// 
// We are *always* looking for talented graphics and technical programmers!
// https://www.bendstudio.com/careers


// Common screen space shadow projection code (GPU):
//--------------------------------------------------------------

// The main shadow generation function is WriteScreenSpaceShadow(), it will read a depth texture, and write to a shadow texture
// This code is setup to target DX12 DXC shader compiler, but has also been tested on PS5 with appropriate API remapping. 
// It can compile to DX11, but requires some modifications (e.g., early-out's use of wave intrinsics is not supported in DX11).
// Note; you can customize the 'EarlyOutPixel' function to perform custom early-out logic to optimize this shader.

// The following Macros must be defined in the compute shader file before including this header:
//		
//		
//		#define WAVE_SIZE 64						// Wavefront size of the compute shader running this code. 
//													// numthreads[WAVE_SIZE, 1, 1]
//													// Only tested with 64.
//		
//		#define SAMPLE_COUNT 60						// Number of shadow samples per-pixel.
//													// Determines overall cost, as this value controls the length of the shadow (in pixels).
//													// The number of texture-reads performed per-thread will be (SAMPLE_COUNT / WAVE_SIZE + 2) * 2.
//													// Recommended starting value is 60 (This would be 4 reads per thread if WAVE_SIZE is 64). A value of 64 would require 6 reads.
//		
//		// Not all shadow samples are treated the same:
//		//	The bulk of samples will average together in to groups of 4, to produce a slightly smoothed result (so one sample cannot fully show the pixel)
//		//	However, the samples very close to the start pixel can optionally be forced to disable this averaging, so a single sample can fully shadow the pixel (HardShadowSamples)
//		//	Plus, a number of the last (most distant) samples can (for a small cost) apply a fade-out effect to soften a hash shadow cutoff (FadeOutSamples)
//		
//		#define HARD_SHADOW_SAMPLES 4				// Number of initial shadow samples that will produce a hard shadow, and not perform sample-averaging.
//													// This trades aliasing for grounding pixels very close to the shadow caster.
//													// Recommended starting value: 4
//		
//		#define FADE_OUT_SAMPLES 8					// Number of samples that will fade out at the end of the shadow (for a minor cost).
//													// Recommended starting value: 8


// #if defined(__HLSL_VERSION) || defined(__hlsl_dx_compiler)
	
	#define USE_HALF_PIXEL_OFFSET 1		// Apply a 0.5 texel offset when sampling a texture. Toggle this macro if the output shadow has odd, regular grid-like artefacts.

	// HLSL enforces that a pixel offset in a Sample() call must be a compile time constant, which isn't always required - and in some cases can give a small perf boost if used.
	#define USE_UV_PIXEL_BIAS 1			// Use Sample(uv + bias) instead of Sample(uv, bias)

// #endif

// This is the list of runtime properties to pass to the shader
// Wherever possible, it is highly recommended to have these values be compile-time constants
struct DispatchParameters
{
	// Visual configuration:
	// These values will require manual tuning.
	// All shadow computation is performed in non-linear depth space (not in world space), so tuned value choices will depend on scene depth distribution (as determined by the Projection Matrix setup).

	float SurfaceThickness;				// This is the assumed thickness of each pixel for shadow-casting, measured as a percentage of the difference in non-linear depth between the sample and FarDepthValue.
										// Recommended starting value: 0.005 (0.5%)

	float BilinearThreshold;			// Percentage threshold for determining if the difference between two depth values represents an edge, and should not perform interpolation.
										// To tune this value, set 'DebugOutputEdgeMask' to true to visualize where edges are being detected.
										// Recommended starting value: 0.02 (2%)

	float ShadowContrast;				// A contrast boost is applied to the transition in/out of shadow.
										// Recommended starting value: 2 or 4. Values >= 1 are valid.

	bool IgnoreEdgePixels;				// If an edge is detected, the edge pixel will not contribute to the shadow.
										// If a very flat surface is being lit and rendered at an grazing angles, the edge detect may incorrectly detect multiple 'edge' pixels along that flat surface.
										// In these cases, the grazing angle of the light may subsequently produce aliasing artefacts in the shadow where these incorrect edges were detected.
										// Setting this value to true would mean that those pixels would not cast a shadow, however it can also thin out otherwise valid shadows, especially on foliage edges.
										// Recommended starting value: false, unless typical scenes have numerous large flat surfaces, in which case true.

	bool UsePrecisionOffset;			// A small offset is applied to account for an imprecise depth buffer (recommend off)


	bool BilinearSamplingOffsetMode;	// There are two modes to compute bilinear samples for shadow depth:
										// true = sampling points for pixels are offset to the wavefront shared ray, shadow depths and starting depths are the same. Can project more jagged/aliased shadow lines in some cases.
										// false = sampling points for pixels are not offset and start from pixel centers. Shadow depths are biased based on depth gradient across the current pixel bilinear sample. Has more issues in back-face / grazing areas.
										// Both modes have subtle visual differences, which may / may not exaggerate depth buffer aliasing that gets projected in to the shadow.
										// Evaluating the visual difference between each mode is recommended, then hard-coding the mode used to optimize the shader.
										// Recommended starting value: false

	// Debug views
	bool DebugOutputEdgeMask;			// Use this to visualize edges, for tuning the 'BilinearThreshold' value.
	bool DebugOutputThreadIndex;		// Debug output to visualize layout of compute threads
	bool DebugOutputWaveIndex;			// Debug output to visualize layout of compute wavefronts, useful to sanity check the Light Coordinate is being computed correctly.

	// Culling / Early out:
	float2 DepthBounds;					// Depth Bounds (min, max) for the on-screen volume of the light. Typically (0,1) for directional lights. Only used when 'UseEarlyOut' is true.

	bool UseEarlyOut;					// Set to true to early-out when depth values are not within [DepthBounds] - otherwise DepthBounds is unused
										// [Optionally customize the 'EarlyOutPixel()' function to perform your own early-out logic, e.g. skipping pixels that a shadow map indicates are already fully occluded]
										// This can dramatically reduce cost when only a small portion of the pixels need a shadow term (e.g., cull out sky pixels), however it does have some overhead (~15%) in worst-case where nothing early-outs
										// Note; Early-out is most efficient when WAVE_SIZE matches the hardware wavefront size - otherwise cross wave communication is required.


	// RenoDX: HARD_SHADOW_SAMPLES and FADE_OUT_SAMPLES at run time (multiples of 4; their sum within the sample count).
	int HardShadowSamples;
	int FadeOutSamples;
	// RenoDX Mirror Screen Edges: past the left, right and bottom edges the depth just inside, mirrored.
	bool MirrorEdges;
	// RenoDX: the shadow fades out between these shares of the far plane's distance (y <= x: none).
	float2 FarFade;
	// RenoDX render scale (O-SS5): render pixels (groupshared entries) per sample, 1 = Bend's one sample per depth texel.
	// Below 1 the march takes one sample per screen pixel (GridValue), so every count of Bend's (the length, hard,
	// fade, its 4 lanes, the near-light window) means on screen what it means at 100%. Read with BEND_SSS_SCREEN_STEPS
	// only.
	float ScreenStep;
#ifdef BEND_SSS_SCREEN_STEPS
	// RenoDX render scale (apd_ O2): the groupshared slots a sample apart (WriteScreenSpaceShadow sets it).
	int GridStride;
#endif
	// RenoDX block skip: the fewest quads (the main loop's 4 samples) a ray takes it from; shorter rays run Bend's loop
	// (BEND_SSS_FIND's samples cost more and pay it back sooner: FindThin's from 24, FindHit's from 40).
	int BlockSkipQuads;
	// RenoDX (R-621, a bug fix: on in every host): one writer a pixel in a dispatch (WriteScreenSpaceShadow's yield); off
	// where the writes do not depend on their order (the light mode's InterlockedAnd of its bits).
	bool UniqueWrites;
	// RenoDX block skip (not with Auto Thickness, whose runs need every sample; not in the *_steps shaders, whose samples
	// lie GridStride slots apart: sss_e2's block test reads Bend's own entries only; src / ours at BlockQuads).
	// BEND_SSS_NO_SKIP compiles both skips out (the same bytes as before them): the *_noskip twins (their code costs
	// time where no block is skipped: screen_space_shadows.hpp's BendShader picks) and Shogun 2's passes.
#if !(defined(BEND_SSS_EXTENDED) && defined(BEND_SSS_AUTO_THICKNESS)) && !defined(BEND_SSS_SCREEN_STEPS) && !defined(BEND_SSS_NO_SKIP)
	#define BEND_SSS_BLOCK_SKIP
	// What WriteScreenSpaceShadow sets for the main loops: the blocks' log2 size (16 where this ray runs Bend's loop: one
	// block past any ray's, never skipped), the blocks built (0: none), the main range's quads.
	uint BlockShift;
	uint BlockCount;
	uint MainQuads;
#endif
#ifdef BEND_SSS_LIGHT_CASTERS
	// RenoDX (Attila's Light Through Foliage): what a depth marked negative shadows keeps this share of the light.
	float CasterLight;
#endif
#ifdef BEND_SSS_EXTENDED
	// RenoDX extended (Attila's sss_bend_extended, with BEND_SSS_LIGHT_CASTERS): Auto Thickness, an occluder's thickness
	// growing by this many windows a sample along its run (0 off); banners where ThinDepth holds their depth (ThinCasters)
	// keep ThinLight of the light; samples nearer the light's screen point than NearLightShare of the pixel's own distance
	// left out (0.5 the sun's; 0 a point light, whose occluders lie anywhere up to it). WriteExtended writes the result,
	// with the first shadowing sample where FindHit (the last one, nearest the light, with BEND_SSS_FIND_LAST: the depth a
	// shadow map holds, Fernando 2005) and the banner sample shadowing most where FindThin. Each only where
	// compiled in (BEND_SSS_AUTO_THICKNESS, BEND_SSS_FIND: their code even when skipped takes registers Bend's waves need).
	float AutoThicknessScale;
	bool ThinCasters;
	float ThinLight;
	Texture2D<float> ThinDepth;
	float NearLightShare;
	bool FindHit;
	bool FindThin;
#endif
#ifdef BEND_SSS_LIGHT_FORM
	// RenoDX (R-817, sss_bend_lights*: the torches' own forms): the light's cull sphere (its list position and
	// sss_lights_reach's R_j, +inf none) and the camera's inverse view projection (b0 c21), which give a written pixel's
	// world point as the light draws' shaders compute theirs.
	float3 LightCullCenter;
	float LightCullRadius;
	float4x4 LightCullInvViewProjection;
#endif

	// Set sensible starting tuning values
	void SetDefaults()
	{
		SurfaceThickness			= 0.005;
		BilinearThreshold			= 0.02;
		ShadowContrast				= 4;
		IgnoreEdgePixels			= false;
		UsePrecisionOffset			= false;
		BilinearSamplingOffsetMode	= false;
		DebugOutputEdgeMask			= false;
		DebugOutputThreadIndex		= false;
		DebugOutputWaveIndex		= false;
		DepthBounds					= float2(0,1);
		UseEarlyOut					= false;
		HardShadowSamples			= HARD_SHADOW_SAMPLES;
		FadeOutSamples				= FADE_OUT_SAMPLES;
		MirrorEdges					= false;
		FarFade						= float2(0, 0);
		ScreenStep					= 1;
		BlockSkipQuads				= 64;
		UniqueWrites				= true;
#ifdef BEND_SSS_EXTENDED
		AutoThicknessScale			= 0;
		ThinCasters					= false;
		ThinLight					= 0;
		NearLightShare				= 0.5;
		FindHit						= false;
		FindThin					= false;
#endif
	}

	// Runtime data returned from BuildDispatchList():
	float4 LightCoordinate;				// Values stored in DispatchList::LightCoordinate_Shader by BuildDispatchList()
	int2 WaveOffset;					// Values stored in DispatchData::WaveOffset_Shader by BuildDispatchList()

	// Renderer Specific Values:
	float FarDepthValue;				// Set to the Depth Buffer Value for the far clip plane, as determined by renderer projection matrix setup (typically 0).
	float NearDepthValue;				// Set to the Depth Buffer Value for the near clip plane, as determined by renderer projection matrix setup (typically 1).

	// Sampling data:
	float2 InvDepthTextureSize;			// Inverse of the texture dimensions for 'DepthTexture' (used to convert from pixel coordinates to UVs)
										// If 'PointBorderSampler' is an Unnormalized sampler, then this value can be hard-coded to 1.
										// The 'USE_HALF_PIXEL_OFFSET' macro might need to be defined if sampling at exact pixel coordinates isn't precise (e.g., if odd patterns appear in the shadow).

	// RenoDX render scale: the depth's full size and its rendered part (FullSize when not scaled), whose pixels the march
	// covers (marching the full size mapped into it read the same depth texel several times: banded self-shadowing on
	// slopes below 100%, ATN debug14).
	float2 FullSize;
	float2 RenderSize;

	Texture2D<float> DepthTexture;		// Depth Buffer Texture (rasterized non-linear depth)
	RWTexture2D<unorm float> OutputTexture;	// Output screen-space shadow buffer (typically single-channel, 8bit)

	SamplerState PointBorderSampler;	// A point sampler, with Wrap Mode set to Clamp-To-Border-Color (D3D12_TEXTURE_ADDRESS_MODE_BORDER), and Border Color set to "FarDepthValue" (typically zero), or some other far-depth value out of DepthBounds.
										// If you have issues where invalid shadows are appearing from off-screen, it is likely that this sampler is not correctly setup
};
	
	// Forward declare:
	// Generate the shadow
	//	Call this function from a compute shader with thread dimensions: numthreads[WAVE_SIZE, 1, 1]
	// 
	//	(int3)	inGroupID:			Compute shader group id register (SV_GroupID)
	//	(int)	inGroupThreadId:	Compute shader group thread id register (SV_GroupThreadID)
	void WriteScreenSpaceShadow(DispatchParameters inParameters, int3 inGroupID, int inGroupThreadID, int inSampleCount);

	float ReadShadowMap(float2 pixel_xy);

#ifdef BEND_SSS_EXTENDED
	// RenoDX extended: what the march found for a pixel. The first sample that shadows it at all (hit, at hit_xy; the last
	// with BEND_SSS_FIND_LAST) and the
	// banner sample that shadows it most (thin, at thin_xy, by thin_weight 0-1), in screen pixels; the pixel's own depth.
	struct ExtendedResult
	{
		bool hit;
		float2 hit_xy;
		bool thin;
		float2 thin_xy;
		float thin_weight;
		float depth;
	};

	// Writes `result` (and what else the includer keeps) for the pixel at `xy`. Declared here, defined by the includer (as
	// ReadShadowMap), which owns the outputs.
	void WriteExtended(DispatchParameters inParameters, int2 xy, float result, ExtendedResult extended);
#endif

#if !defined(WAVE_SIZE) || !defined(SAMPLE_COUNT) || !defined(HARD_SHADOW_SAMPLES) || !defined(FADE_OUT_SAMPLES)
	#error Before including bend_sss_gpu.h, four macros must be defined to configure the shader compile: WAVE_SIZE, SAMPLE_COUNT, HARD_SHADOW_SAMPLES, and FADE_OUT_SAMPLES. See the top of this file for details.
#else

	static bool EarlyOutPixel(struct DispatchParameters inParameters, int2 pixel_xy, float depth)
	{
		//OPTIONAL TODO; customize this function to return true if the pixel should early-out for custom reasons. E.g., A shadow map pass already found the pixel was in shadow / backfaced, etc.
		// Recommended to keep this code very simple!

		// Example:
		// return inParameters.CustomShadowMapTerm[pixel_xy] == 0;

		// (void)pixel_xy;	//unused by this implementation, avoid potential compiler warning.

		// The compiled code will be more optimal if the 'depth' value is not referenced.
		return depth >= inParameters.DepthBounds.y || depth <= inParameters.DepthBounds.x;
	}

	// RenoDX render scale: a rendered pixel's depth UV (off screen: the border, far depth). With MirrorEdges, past the
	// left, right and bottom edges the depth just inside them (ATN, Attila: grass at the border unshadowed when every ray
	// runs off the screen). Not past the top: the far side, where the mirrored ground comes nearer and shadows everything
	// below it (ATN debug10).
	float2 RenderDepthUV(DispatchParameters inParameters, float2 xy)
	{
		float2 uv = xy / inParameters.RenderSize;
		if (inParameters.MirrorEdges)
		{
			uv.x = (uv.x < 0) ? -uv.x : ((uv.x > 1) ? 2 - uv.x : uv.x);
			uv.y = (uv.y > 1) ? 2 - uv.y : uv.y;
		}
		return all(abs(uv - 0.5) < 0.5) ? uv * (inParameters.RenderSize / inParameters.FullSize) : uv;
	}

	// RenoDX (R-621): the position math `precise` in the *_precise forms (BEND_SSS_PRECISE_POSITIONS: Precise Shadows,
	// screen_space_shadows.hpp; off by default, ATN 12-04). fxc's default lets the driver refactor arithmetic (fuse a mul
	// and an add, or not: the RTX 5090 fuses fxc's mad, R-617); a precise instruction keeps the spec's order and rounding
	// (D3D11.3 functional spec 22.3.2 REFACTORING_ALLOWED, 3.1.3), so the two copies of a position WriteScreenSpaceShadow
	// compares (its own and its ring predecessor's) are the same bits on one device by rule. fxc does not keep it to the
	// position: any `precise` in the shader marks most of it precise, Bend's march loops included (their mads split into
	// mul + add: sss_bend's loop mads 9 -> 4, extended_find's 13 -> 1; R621-G6: +0.23 ms on average at 4K), even a
	// precise copy used for the write pixel alone (D-8's P2 form, tried: the same spread, a dead copy too). Without it the
	// two copies compile alike (one function, inlined twice) and the 5090 kept one writer a pixel in every case 16 config;
	// with BEND_SSS_ALL_WRITES these are Bend's bytes as before R-621.
#ifdef BEND_SSS_PRECISE_POSITIONS
	#define BEND_SSS_PRECISE precise
#else
	#define BEND_SSS_PRECISE
#endif
	// The plain march's NearLightShare (the extended forms': DispatchParameters' field) [OURS OP-051: Bend's is 0; 0.5 because
	// of the faint lines behind hills]; tests set it (tw_screen_space_shadows case 17: 0).
#ifndef BEND_SSS_NEAR_LIGHT_SHARE
	#define BEND_SSS_NEAR_LIGHT_SHARE 0.5
#endif
	// RenoDX (R-817 L2): WriteScreenSpaceShadow's read count, which the light forms cut where the reads past the light's
	// screen point hold only samples that change nothing.
#ifdef BEND_SSS_LIGHT_FORM
	#define BEND_SSS_READ_COUNT_CONST
#else
	#define BEND_SSS_READ_COUNT_CONST const
#endif

#ifdef BEND_SSS_LIGHT_FORM
	// R-817 L1's slack [OURS: a light draw takes the bit of the listed light nearest it within RT_LIGHT_MATCH_DISTANCE
	// (0.25 m, rt_local_lights.hlsli), so the slack is that plus 0.00992167 m (just under 1 cm; the design's 0.26 m:
	// round_notes plan_1117 designs\d_sssl_1205.md 2.2)]; and its shader's world point (`precise` dp4s) may lie this many
	// depth ulps along the ray from this one's (the w term's one rounding, cancelling at far depth: 2 at least, 4 twice that;
	// test only: other counts).
	#define LIGHT_CULL_SLACK_M 0.25992167
	#ifndef LIGHT_CULL_DEPTH_ULPS
		#define LIGHT_CULL_DEPTH_ULPS 4
	#endif

	// A render pixel's world point at `ndc` and its depth, as the light draws' shaders compute it (their c21).
	float3 LightFormWorld(DispatchParameters inParameters, float2 ndc, float depth)
	{
		const float4 world = mul(float4(ndc, depth, 1), inParameters.LightCullInvViewProjection);
		return world.xyz / world.w;
	}
#endif

	// Gets the start pixel coordinates for the pixels in the wavefront
	// Also returns the delta to get to the next pixel after WAVE_COUNT pixels along the ray
	// RenoDX (R-621): and the group before this one on its ring (`outPreviousGroup`, w 1 where it is in the dispatch).
	static void ComputeWavefrontExtents(DispatchParameters inParameters, int3 inGroupID, uint inGroupThreadID, out float2 outDeltaXY, out float2 outPixelXY, out float outPixelDistance, out bool outMajorAxisX,
	                                    out int4 outPreviousGroup)
	{
		int2 xy = inGroupID.yz * WAVE_SIZE + inParameters.WaveOffset.xy;

		//integer light position / fractional component
		float2 light_xy = floor(inParameters.LightCoordinate.xy) + 0.5;
		float2 light_xy_fraction = inParameters.LightCoordinate.xy - light_xy;
		bool reverse_direction = inParameters.LightCoordinate.w > 0.0f;

		int2 sign_xy = sign(xy);
		bool horizontal = abs(xy.x + sign_xy.y) < abs(xy.y - sign_xy.x);

		int2 axis;
		axis.x = horizontal ? (+sign_xy.y) : (0);
		axis.y = horizontal ? (0) : (-sign_xy.x);

		// RenoDX (R-621; [OURS: Bend has no owner for a pixel that two waves write: UniqueWrites below]; round_notes
		// plan_1117 designs\d8_bend_tile_ownership.md 3.1, rule 1): the ring predecessor, the wave whose start lies one pixel back along the block's spread line (towards the lower block
		// index); past the block's first wave the block before's last. Its block index below 0: none in the dispatch.
		// The upper bounds hold by construction (the dispatch list unchanged).
		{
			const int along = horizontal ? sign_xy.y : -sign_xy.x;
#if BEND_SSS_OWNER_MUTANT == 1
			// Test only (tw_screen_space_shadows case 16, mutant A's CONTROL: must leave double writes): two waves back.
			const int previous_step = 2;
#else
			const int previous_step = 1;
#endif
			int3 previous = int3(inGroupID.x + ((along > 0) ? -previous_step : previous_step), inGroupID.yz);
			if (previous.x < 0 || previous.x >= WAVE_SIZE)
			{
				previous.x = (along > 0) ? WAVE_SIZE - 1 : 0;
				previous.yz -= horizontal ? int2(1, 0) : int2(0, 1);
			}
			outPreviousGroup = int4(previous, all(previous.yz >= 0) ? 1 : 0);
		}

		// Apply wave offset
		xy = axis * (int)inGroupID.x + xy;
		float2 xy_f = (float2)xy;

		// For interpolation to the light center, we only really care about the larger of the two axis
		bool x_axis_major = abs(xy_f.x) > abs(xy_f.y);
		float major_axis = x_axis_major ? xy_f.x : xy_f.y;

		float major_axis_start = abs(major_axis);
		float major_axis_end = abs(major_axis) - (float)WAVE_SIZE;

		float ma_light_frac = x_axis_major ? light_xy_fraction.x : light_xy_fraction.y;
		ma_light_frac = major_axis > 0 ? -ma_light_frac : ma_light_frac;

		// back in to screen direction
		float2 start_xy = xy_f + light_xy;

		// For the very inner most ring, we need to interpolate to a pixel centered UV, so the UV->pixel rounding doesn't skip output pixels
		float2 end_xy = lerp(inParameters.LightCoordinate.xy, start_xy, (major_axis_end + ma_light_frac) / (major_axis_start + ma_light_frac));

		// The major axis should be a round number
		float2 xy_delta = (start_xy - end_xy);

		// Inverse the read order when reverse direction is true
		float thread_step = (float)(inGroupThreadID ^ (reverse_direction ? 0 : (WAVE_SIZE - 1)));

		BEND_SSS_PRECISE float2 pixel_xy = lerp(start_xy, end_xy, thread_step / (float)WAVE_SIZE);
		float pixel_distance = major_axis_start - thread_step + ma_light_frac;

		outPixelXY = pixel_xy;
		outPixelDistance = pixel_distance;
		outDeltaXY = xy_delta;
		outMajorAxisX = x_axis_major;
	}

	// Number of bilinear sample reads performed per-thread
	// RenoDX: groupshared sized for the tier's most samples (SAMPLE_COUNT, sss_bend's S1 tiers);
	// WriteScreenSpaceShadow's inSampleCount (Shadow samples, at run time) reads read_count per thread. v25: each read's
	// shadow depth goes to groupshared in the read loop (Bend keeps 4 arrays of READ_COUNT per thread for a second loop:
	// 248 registers at 3840), and the loops run (unrolled, 3840 samples would be tens of thousands of instructions per
	// count); the results are Bend's.
	#define READ_COUNT (SAMPLE_COUNT / WAVE_SIZE + 2)

	// Common shared data
	groupshared float DepthData[READ_COUNT * WAVE_SIZE];
#ifdef BEND_SSS_LIGHT_CASTERS
	// RenoDX: the least a sample's depth delta counts for (0 a solid caster).
	groupshared float LightData[READ_COUNT * WAVE_SIZE];
#endif
	groupshared bool LdsEarlyOut;
#ifdef BEND_SSS_LIGHT_FORM
	// RenoDX (R-817 L1): the group's vote, 1 where a lane is in the light's reach.
	groupshared uint LightCullVote;
#endif

#ifdef BEND_SSS_BLOCK_SKIP
	// RenoDX block skip: the least and the most stored depth of each BEND_SSS_BLOCK DepthData entries, which the main loop
	// tests before reading them. Blocks of 16; of 32 where the bounds of 16 would not fit SM 5's 32 KB of groupshared
	// (Shogun 2's light caster passes at 3840 samples). BEND_SSS_TEST_SKIP_QUADS (test only) sets the fewest quads the
	// block skip runs from (0: every ray).
	#if (READ_COUNT * WAVE_SIZE * (1 + defined(BEND_SSS_LIGHT_CASTERS)) + READ_COUNT * WAVE_SIZE / 8) * 4 > 32768
		#define BEND_SSS_BLOCK 32
		#define BEND_SSS_BLOCK_SHIFT 5
	#else
		#define BEND_SSS_BLOCK 16
		#define BEND_SSS_BLOCK_SHIFT 4
	#endif
	groupshared float BlockLow[READ_COUNT * WAVE_SIZE / BEND_SSS_BLOCK];
	groupshared float BlockHigh[READ_COUNT * WAVE_SIZE / BEND_SSS_BLOCK];
#endif
#if defined(BEND_SSS_TEST_COUNTERS) || defined(BEND_SSS_TEST_WRITES) || defined(BEND_SSS_TEST_DISPATCH_WRITES)
	// Test harness only (test/tw_screen_space_shadows' block skip case, case 16), never in an add-on: the block skip's
	// counts, each pixel's writes.
	RWByteAddressBuffer BendTestCounters : register(u7);
#endif
#ifdef BEND_SSS_TEST_DISPATCH_WRITES
	// The dispatch whose writes these are (the caller's, 0-7: each pixel's writes counted per dispatch).
	static uint BendTestDispatch = 0;
#endif
#ifdef BEND_SSS_TEST_WRITES
	// The pass whose writes these are (the caller's: 1 its light mode), each pass's pixels apart.
	static uint BendTestPass = 0;
#endif
#ifdef BEND_SSS_TEST_COUNTERS
	// The lane's counts (WriteScreenSpaceShadow adds them up): x its blocks, y those skipped, z samples within the window
	// in skipped blocks, w quads marched; samples in skipped blocks within 1e-3 past the window's edge; samples within the
	// window with depth_scale <= 0.
	static uint4 BendTestCounts = 0;
	static uint BendTestNear = 0;
	static uint BendTestFlippedInside = 0;
#endif

	// Sample `n` of the march from groupshared: x its parallel-space depth (Bend's stored depth), y its light casters'
	// least delta (0 without BEND_SSS_LIGHT_CASTERS). Without BEND_SSS_SCREEN_STEPS entry `sample_index` + n itself
	// (Bend's loops' reads); with it the grid slot GridStride x n past the lane's first (`sample_index`), GridValue's
	// value at the sample's position (the grid pass in WriteScreenSpaceShadow).
	float2 ScreenSample(DispatchParameters inParameters, int sample_index, int n)
	{
#ifdef BEND_SSS_SCREEN_STEPS
		const int k = sample_index + n * inParameters.GridStride;
#else
		const int k = sample_index + n;
#endif
#ifdef BEND_SSS_LIGHT_CASTERS
		return float2(DepthData[k], LightData[k]);
#else
		return float2(DepthData[k], 0);
#endif
	}

#ifdef BEND_SSS_SCREEN_STEPS
	// RenoDX render scale (O-SS5, round_notes plan_1117 designs\sss_scale_thickness.md 2.2): the value at render position
	// a + f along the wave's ray (entry a, 0 <= f < 1; entry k lies k render pixels past lane 0's own read, entry 0),
	// `nearer_b` f's nearer entry a + 1, `a_distance` entry a's distance. The O-SS5 estimator as A' had it per sample (fx8_
	// reland 5c2c5042f's ScreenSample), moved here unchanged but for the two marked deviations (apd_ O2, designs\
	// sss_aprime_cheaper.md 5: a_distance from the grid thread, nearer_b in integers). On an entry (f 0) the entry
	// itself, Bend's to the bit. Between two entries:
	// - on one surface (src: Bend's bilinear edge test, its BilinearThreshold of the remaining depth, here along the ray;
	//   neither entry left out near the light, 1e10) [OURS, deviation from the design: and a step over one window,
	//   SurfaceThickness of the remaining depth, within a window of the steps before and after it, since Bend's 2%
	//   (/ share) took a caster up to 6 windows before the surface behind it for one surface and the lerp's ramp to it
	//   shadowed what lies behind the caster, tw_screen_space_shadows W2; or a step within one window going the way
	//   of both, a gap that small within Bend's own thickness, since the minor axis's staircase, F7, keeps sloped
	//   ground's steps from equal (grazing ground near the light at 33%, WARP: mean occlusion 0.031 without this, 0.063
	//   with it, 100%'s 0.083), while a thin caster's steps turn back, its lerp a tent narrower than the caster, W4]:
	//   [OURS: the raw depths lerped and projected again with the sample's own distance, exact on planes (z / w and the
	//   distance are affine along the ray: their steps equal; a lerp of the stored depths is off by O(1 / distance^2))];
	// - across an edge [OURS: the nearer entry: a point-sampled depth of the same edge at screen resolution; a lerp
	//   across it would ramp from the caster to the background, an infinitely thick caster]. Its stored depth as it is:
	//   the march tests it against the pixel's own light ray, constant in this space, so it tests that texel as 100%
	//   would (its raw depth at the sample's distance instead moves it off its light ray: near the light's point false
	//   shadows, grazing ground's mean occlusion 0.57 at 33% against 100%'s 0.08).
	// The light casters' delta is the nearer entry's [OURS: a sub-sample takes the nearer texel's material, as a full
	// size G-buffer read would].
	// apd_ O2 [OURS: A' branched on f != 0 per sample; here every grid point takes the one path (f 0 selects the entry's
	// own values), since the grid pass runs a point a thread and both kinds of point lie in one round].
	float2 GridValue(DispatchParameters inParameters, int a, float f, bool nearer_b, float a_distance, float direction)
	{
		float stored = DepthData[a];
#ifdef BEND_SSS_LIGHT_CASTERS
		float light = LightData[a];
#else
		float light = 0;
#endif
		{
			const float b_stored = DepthData[a + 1];
			const float a_depth = stored * a_distance + inParameters.LightCoordinate.z;
			const float b_depth = b_stored * (a_distance + direction) + inParameters.LightCoordinate.z;
			const float step = b_depth - a_depth;
			const float after_step = DepthData[a + 2] * (a_distance + 2 * direction) + inParameters.LightCoordinate.z - b_depth;
			// The entry before a: the pixel before it on the ray (none before the first wave's own reads: the step after
			// alone).
			const float before_step = (a > 0) ? (a_depth - (DepthData[max(a - 1, 0)] * (a_distance - direction) + inParameters.LightCoordinate.z)) : step;
			const float remaining = abs(inParameters.FarDepthValue - a_depth);
			const float window = inParameters.SurfaceThickness * remaining;
			const bool one_surface = abs(stored) < 9.998519e8 && abs(b_stored) < 9.9992083e8 && abs(step) <= inParameters.BilinearThreshold * remaining
			                         && ((abs(after_step - step) <= window && abs(step - before_step) <= window)
			                             || (abs(step) <= window && step * after_step >= 0 && step * before_step >= 0));
			// apd_ O2 (deviation, arithmetic): the sample's distance a_distance + f x direction, A''s the lane's
			// first_sample_distance + (q + 1) x direction (equal in real arithmetic, a few ulps apart in float).
#if BEND_SSS_STEP_CONTROL == 1
			// Test only (tw_screen_space_shadows case 11, W5's CONTROL): ATN debug14's staircase, the nearer texel's depth
			// at the sample's own distance.
			if (f != 0)
				stored = ((nearer_b ? b_depth : a_depth) - inParameters.LightCoordinate.z) / (a_distance + f * direction);
#else
			if (f != 0 && one_surface)
				stored = (lerp(a_depth, b_depth, f) - inParameters.LightCoordinate.z) / (a_distance + f * direction);
			else if (nearer_b)
				stored = b_stored;
#endif
#ifdef BEND_SSS_LIGHT_CASTERS
			if (nearer_b)
				light = LightData[a + 1];
#endif
		}
		return float2(stored, light);
	}
#endif

#ifdef BEND_SSS_BLOCK_SKIP
	// RenoDX block skip, both marches' main loops (BendLoops', the extended one): the quads of `block` the lane at
	// `sample_index` marches, [quad_begin, quad_end); false where none. Bend's quads (sample H + 4q + k into lane k,
	// q < MainQuads: up to 3 samples past N - F where N - F - H is no multiple of 4, as Bend's loop reads them), only
	// those touching a block that may hold a sample within the shadow window. A sample counts only through a minimum
	// with the 1 the lanes start from (which the contrast keeps 1), so one whose offset is at least 1 away changes
	// nothing. A block is skipped when the offsets (start_depth - depth x depth_scale, the samples' own form) of its
	// least and its most depth both lie past +window or both past -window: every sample's lies between them, for
	// depth_scale of either sign (negative at the light's screen point). The margin, 1e-5 x (|start_depth| + 1) of the
	// start_depth scaled, covers an ulp between the test's and a sample's instruction forms; NaN never skips. Quads in
	// ascending order, each once (`next_quad` one past those marched; one over two blocks with the first), keep
	// FindHit's first or last and FindThin's earliest; blocks past those built (only with fewer than 2 fade-out samples) are
	// marched.
	// src: the min / max empty-space skip of Tevs, Ihrke, Seidel 2008 "Maximum Mipmaps for Fast, Accurate, and Scalable
	// Dynamic Height Field Rendering" and McGuire & Mara 2014 JCGT "Efficient GPU Screen-Space Ray Tracing" (Hi-Z);
	// in 1D along a ray's row: Chen, Baran, Durand, Jarosz, I3D 2011. Details (OP-052): a sign-aware two-sided window test and
	// the ulp margin, as Bend's march reads one ray's entries against a window with two sides, not against a height field.
	bool BlockQuads(DispatchParameters inParameters, uint block, int sample_index, float start_depth, float depth_scale, uint next_quad,
	                out uint quad_begin, out uint quad_end)
	{
		quad_begin = 0;
		quad_end = 0;
		const uint first_entry = (uint)(sample_index + inParameters.HardShadowSamples);
		const uint block_first = max(block << inParameters.BlockShift, first_entry);
		const uint block_end = min((block + 1) << inParameters.BlockShift, first_entry + 4 * inParameters.MainQuads);
		if (block_first >= block_end)
			return false;
#ifdef BEND_SSS_TEST_MARGIN
		const float window = 1 + BEND_SSS_TEST_MARGIN;
#else
		const float window = 1 + 1e-5 * (abs(start_depth) + 1);
#endif
		const float low_offset = start_depth - BlockLow[block] * depth_scale;
		const float high_offset = start_depth - BlockHigh[block] * depth_scale;
#if defined(BEND_SSS_TEST_SKIP_ALL)
		const bool skip = inParameters.BlockShift == BEND_SSS_BLOCK_SHIFT;
#elif defined(BEND_SSS_TEST_SIGNED)
		// Rev 0's test: depth_scale > 0 taken for granted (low_offset the interval's lower end).
		const bool skip = block < inParameters.BlockCount && !(low_offset > -window && high_offset < window);
#else
		const bool skip = block < inParameters.BlockCount
		                  && ((low_offset >= window && high_offset >= window) || (low_offset <= -window && high_offset <= -window));
#endif
		quad_begin = max(next_quad, (block_first - first_entry) >> 2);
		// One past the last quad touching the block (the main range's last at most).
		quad_end = (block_end - first_entry + 3) >> 2;
#ifdef BEND_SSS_TEST_COUNTERS
		BendTestCounts.x += 1;
		if (skip)
		{
			BendTestCounts.y += 1;
			[loop] for (uint entry = block_first; entry < block_end; entry++)
			{
				const float offset = abs(start_depth - DepthData[entry] * depth_scale);
				BendTestCounts.z += (offset < 1) ? 1 : 0;
				BendTestNear += (offset < 1.001) ? 1 : 0;
			}
		}
		else
		{
			BendTestCounts.w += quad_end - quad_begin;
		}
		if (depth_scale <= 0)
		{
			[loop] for (uint entry = block_first; entry < block_end; entry++)
				BendTestFlippedInside += (abs(start_depth - DepthData[entry] * depth_scale) < 1) ? 1 : 0;
		}
#endif
		return !skip;
	}
#endif

#ifdef BEND_SSS_EXTENDED
	// RenoDX extended: what the loops carry between samples. Auto Thickness's run (its first sample, the depth and step of
	// the sample before); the first or last shadowing sample (FindHit), the banner sample shadowing most and by how much (FindThin):
	// one each, not one a lane (fewer registers: Bend waits on groupshared reads, its speed is how many waves fit).
	struct ExtendedState
	{
		int run_start;
		float previous_depth;
		float previous_step;
		int hit;
		int thin;
		float thin_weight;
#ifdef BEND_SSS_FIND_LAST
		float4 fade_out;	// what the fade-out loop adds to these samples' deltas, 0 before it
#endif
	};

	// Samples `first` to `first` + 3 (groupshared from `sample_index` on) against `start_depth` as Bend's loops take them
	// (their depth delta after the light casters' least), the extended march's on top: Auto Thickness (Bjorn Ottosson's "as
	// thick as it is wide", CC0, as bitmask.hlsli's): a run starts where the depth jumps more than a window from the sample
	// before or bends by more than half of one; a sample's back lies 2 (m - 1) windows further than Bend's, m growing along
	// the run, its front edge Bend's; light casters (foliage, banners) stay thin.
	// RenoDX render scale: the samples ScreenSample's.
	float4 ExtendedDeltas(DispatchParameters inParameters, inout ExtendedState state, int first, int sample_index, float start_depth,
	                      float depth_scale, float z_sign)
	{
		const int4 index = first + int4(0, 1, 2, 3);
		const float2 samples[4] = {ScreenSample(inParameters, sample_index, first), ScreenSample(inParameters, sample_index, first + 1),
		                           ScreenSample(inParameters, sample_index, first + 2), ScreenSample(inParameters, sample_index, first + 3)};
		const float4 sample_depth = float4(samples[0].x, samples[1].x, samples[2].x, samples[3].x) * depth_scale;
		const float4 light_data = float4(samples[0].y, samples[1].y, samples[2].y, samples[3].y);
		const float4 offset = start_depth - sample_depth;
		float4 depth_delta = abs(offset);
#ifdef BEND_SSS_AUTO_THICKNESS
		[branch] if (inParameters.AutoThicknessScale > 0)
		{
			const float4 step = sample_depth - float4(state.previous_depth, sample_depth.xyz);
			const float4 bend = step - float4(state.previous_step, step.xyz);
			// Each sample's run's first sample: the last break up to it.
			int4 starts = (abs(step) > 1 || abs(bend) > 0.5) ? index : state.run_start;
			starts.y = max(starts.y, starts.x);
			starts.z = max(starts.z, starts.y);
			starts.w = max(starts.w, starts.z);
			state.run_start = starts.w;
			state.previous_depth = sample_depth.w;
			state.previous_step = step.w;
			const float4 m = (light_data != 0) ? 1 : min(1 + (float4)(index - starts) * inParameters.AutoThicknessScale, 16);
			const float4 behind = offset * z_sign;
			depth_delta = max(-behind, behind - 2 * (m - 1));
		}
#endif
#ifdef BEND_SSS_FIND
#ifdef BEND_SSS_FIND_LAST
		// The loops run in ascending order. A faded sample that shadows nothing is no blocker.
		[branch] if (inParameters.FindHit)
		{
			const bool4 shadows = depth_delta + state.fade_out < 1;
			state.hit = max(state.hit, shadows.w ? index.w : shadows.z ? index.z : shadows.y ? index.y : shadows.x ? index.x : -1);
		}
#else
		[branch] if (inParameters.FindHit && state.hit < 0)
		{
			const bool4 shadows = depth_delta < 1;
			state.hit = shadows.x ? index.x : shadows.y ? index.y : shadows.z ? index.z : shadows.w ? index.w : -1;
		}
#endif
		[branch] if (inParameters.FindThin)
		{
			const float4 weight = (light_data < 0 && depth_delta < 1)
			                          ? 1 - saturate(depth_delta * inParameters.ShadowContrast + (1 - inParameters.ShadowContrast))
			                          : 0;
			const float most = max(max(weight.x, weight.y), max(weight.z, weight.w));
			if (most > state.thin_weight)
			{
				state.thin_weight = most;
				state.thin = (weight.x == most) ? index.x : (weight.y == most) ? index.y : (weight.z == most) ? index.z : index.w;
			}
		}
#endif
		return max(depth_delta, abs(light_data));
	}

	#if defined(BEND_SSS_LIGHT_FORM) && defined(BEND_SSS_LIGHT_FIRST_HIT)
		// R-817 L3 (src: McGuire & Mara 2014 JCGT "Efficient GPU Screen-Space Ray Tracing", first-hit termination, BSD-2, idea
		// only) [OURS: the threshold: Bend's term is a minimum and a 4-lane average, not one hit]: the light mode clears the
		// bit where the shadow term min(hard, average of the 4 lanes) after the contrast is below 0.5; every sample only
		// lowers hard and the lanes, and each step is monotone, so a term already below it stays below. The margin covers a driver
		// rounding this test and the final result apart (R-617: fused or not); lanes between march on.
		#if BEND_SSS_LIGHT_MUTANT == 6
			#define LIGHT_FIRST_HIT_TERM 0.5	// Test only (M6, information): no margin.
		#else
			#define LIGHT_FIRST_HIT_TERM 0.4999
		#endif
		bool LightFirstHit(DispatchParameters inParameters, float hard_shadow, float4 shadow_value)
		{
			const float4 lanes = saturate(shadow_value * inParameters.ShadowContrast + (1 - inParameters.ShadowContrast));
			const float hard = saturate(hard_shadow * inParameters.ShadowContrast + (1 - inParameters.ShadowContrast));
			return min(hard, dot(lanes, 0.25)) < LIGHT_FIRST_HIT_TERM;
		}
	#endif
#endif

#ifndef BEND_SSS_EXTENDED
	// Bend's three loops (WriteScreenSpaceShadow's, moved: Bend Studio's bend_sss_gpu.h): the hard samples into
	// `hard_shadow`, the main and fade-out samples into the 4 lanes of `shadow_value`. `with_light` false (a literal: the
	// light casters' reads compiled out of that copy) leaves the light casters' deltas out (apd_ O2d, below). `i` the
	// caller's loop counter [OURS: a counter of its own moved the plain shaders' registers, their fxc output no longer
	// the bit-identical one]. With BEND_SSS_BLOCK_SKIP the main loop marches BlockQuads' quads alone.
	void BendLoops(DispatchParameters inParameters, int sample_index, int inSampleCount, float start_depth, float depth_scale, bool with_light, inout int i,
	               inout float hard_shadow, inout float4 shadow_value)
	{
		// The first number of hard shadow samples, a single pixel can produce a full shadow
		// (RenoDX render scale: every sample of the three loops ScreenSample's)
		[loop] for (i = 0; i < inParameters.HardShadowSamples; i++)
		{
			const float2 hard_sample = ScreenSample(inParameters, sample_index, i);
			float depth_delta = abs(start_depth - hard_sample.x * depth_scale);
#ifdef BEND_SSS_LIGHT_CASTERS
			if (with_light)
				depth_delta = max(depth_delta, hard_sample.y);
#endif

			// We want to find the distance of the sample that is closest to the reference depth
			hard_shadow = min(hard_shadow, depth_delta);
		}

		// Brute force go!
		// The main shadow samples, averaged in to a set of 4 shadow values
		// RenoDX: 4 per iteration, sample i into component i & 3 as Bend's (HARD_SHADOW_SAMPLES, FADE_OUT_SAMPLES and
		// the sample counts are multiples of 4).
#ifdef BEND_SSS_BLOCK_SKIP
		// RenoDX block skip: every lane's blocks in one loop (its bounds broadcasts), each lane marching its own quads
		// (BlockQuads).
		uint next_quad = 0;
		[loop] for (uint block = (1 + (uint)inParameters.HardShadowSamples) >> inParameters.BlockShift;
		            (block << inParameters.BlockShift) < WAVE_SIZE + (uint)inParameters.HardShadowSamples + 4 * inParameters.MainQuads; block++)
		{
			uint quad_begin;
			uint quad_end;
			if (!BlockQuads(inParameters, block, sample_index, start_depth, depth_scale, next_quad, quad_begin, quad_end))
				continue;
			[loop] for (uint quad = quad_begin; quad < quad_end; quad++)
			{
				i = inParameters.HardShadowSamples + 4 * (int)quad;
#else
		[loop] for (i = inParameters.HardShadowSamples; i < inSampleCount - inParameters.FadeOutSamples; i += 4)
		{
#endif
			const float2 main_samples[4] = {ScreenSample(inParameters, sample_index, i),
			                                ScreenSample(inParameters, sample_index, i + 1),
			                                ScreenSample(inParameters, sample_index, i + 2),
			                                ScreenSample(inParameters, sample_index, i + 3)};
			float4 depth_delta = abs(start_depth - float4(main_samples[0].x, main_samples[1].x, main_samples[2].x, main_samples[3].x) * depth_scale);
#ifdef BEND_SSS_LIGHT_CASTERS
			if (with_light)
				depth_delta = max(depth_delta, float4(main_samples[0].y, main_samples[1].y, main_samples[2].y, main_samples[3].y));
#endif

			// Do the same as the hard_shadow code above, but this will accumulate to 4 separate values.
			// By using 4 values, the average shadow can be taken, which can help soften single-pixel shadows.
			shadow_value = min(shadow_value, depth_delta);
#ifdef BEND_SSS_BLOCK_SKIP
			}
			next_quad = quad_end;
#endif
		}

		// Final fade out samples (RenoDX: counted from the first, fade; Bend's i is inSampleCount - FADE_OUT_SAMPLES + fade)
		[loop] for (int fade = 0; fade < inParameters.FadeOutSamples; fade++)
		{
			const float2 fade_sample = ScreenSample(inParameters, sample_index, inSampleCount - inParameters.FadeOutSamples + fade);
			float depth_delta = abs(start_depth - fade_sample.x * depth_scale);
#ifdef BEND_SSS_LIGHT_CASTERS
			if (with_light)
				depth_delta = max(depth_delta, fade_sample.y);
#endif

			// Add the fade value to these samples
			const float fade_out = (float)(fade + 1) / (float)(inParameters.FadeOutSamples + 1) * 0.75;

			// RenoDX: its component by a mask (a run-time count: no unrolled indexing).
			const bool4 lane = ((fade & 3) == int4(0, 1, 2, 3));
			shadow_value = lane ? min(shadow_value, depth_delta + fade_out) : shadow_value;
		}
	}
#endif

	// Generate the shadow
	//	Call this function from a compute shader with thread dimensions: numthreads[WAVE_SIZE, 1, 1]
	// 
	//	(int3)	inGroupID:			Compute shader group id register (SV_GroupID)
	//	(int)	inGroupThreadId:	Compute shader group thread id register (SV_GroupThreadID)
	void WriteScreenSpaceShadow(DispatchParameters inParameters, int3 inGroupID, int inGroupThreadID, int inSampleCount)
	{
#ifdef BEND_SSS_SCREEN_STEPS
		// RenoDX render scale, apd_ O2 (OP-052): one shared screen grid, Bend has no render scale; steps in screen pixels [as
		// Community Shaders' DynamicRes] (round_notes
		// designs\sss_aprime_cheaper.md 3.1, 3.4):
		// grid point j lies j x grid_u / grid_v render pixels past entry 0 (lane 0's own read), the lane's sample n is
		// point grid_base + n x grid_p. A value there depends on the entries and uniform constants alone, not on the lane,
		// so one evaluation a point serves every lane whose samples land on it.
		// - Exact: the share p / q with the least q in 2..4 (2/3, 1/2, 1/3, 3/4): thirds at 2/3, the lanes' samples A''s
		//   positions (lane L's n at L + (n + 1) x share).
		// - Else one point a screen pixel (render / full width), a lane's first the point nearest A''s first sample [OURS,
		//   deviation: no small share p / q puts every sample on a grid point; its samples move by at most half a screen pixel].
		// - Slots: point j in groupshared slot j + 2, all within the tier's READ_COUNT x WAVE_SIZE (no new groupshared):
		//   exact where it fits, else one point a screen pixel, else the samples cut to fit with the fade moved in
		//   [OURS, deviation: no more slots than the tier's; 1920 samples at 50% and below, -4 at 50%]. S1: the host picks the 512 tier only where these choices
		//   are the 1920 tier's (screen_space_shadows.hpp's BendShader mirrors them).
		const uint render_w = (uint)inParameters.RenderSize.x;
		const uint full_w = (uint)inParameters.FullSize.x;
#if BEND_SSS_STEP_CONTROL == 4
		// Test only (tw_screen_space_shadows case 11, W1's CONTROL, the wrapper's ScreenStep 0.5): half a render pixel a
		// sample at any scale.
		uint grid_u = 1;
		uint grid_v = 2;
		uint grid_p = 1;
#else
		uint grid_u = render_w;
		uint grid_v = full_w;
		uint grid_p = 1;
		[unroll] for (uint q = 4; q >= 2; q--)
		{
			if ((render_w * q) % full_w == 0)
			{
				grid_u = 1;
				grid_v = q;
				grid_p = render_w * q / full_w;
			}
		}
		if (((WAVE_SIZE - 1) * grid_v + grid_u / 2) / grid_u + grid_p * (uint)inSampleCount + 4 > READ_COUNT * WAVE_SIZE)
		{
			grid_u = render_w;
			grid_v = full_w;
			grid_p = 1;
		}
#endif
		// The last lane's first point; the grid's points (G + 3 <= the slots).
		const uint last_base = ((WAVE_SIZE - 1) * grid_v + grid_u / 2) / grid_u + grid_p;
		inSampleCount = min(inSampleCount, (int)(((READ_COUNT * WAVE_SIZE - 4 - last_base) / grid_p + 1) & ~3u));
		inParameters.FadeOutSamples = max(min(inParameters.FadeOutSamples, inSampleCount - inParameters.HardShadowSamples) & ~3, 4);
		inParameters.GridStride = (int)grid_p;
		const uint grid_count = last_base + (uint)(inSampleCount - 1) * grid_p + 1;
		// The reads cover the entries the grid reads: up to the last point's entry + 2.
		BEND_SSS_READ_COUNT_CONST int read_count = (int)(((grid_count - 1) * grid_u / grid_v + 3 + WAVE_SIZE - 1) / WAVE_SIZE);
		// Auto Thickness's first previous depth (Bend's DepthData[sample_index - 1]: the grid overwrites that slot).
		float own_stored = 0;
#else
		BEND_SSS_READ_COUNT_CONST int read_count = inSampleCount / WAVE_SIZE + 2;
#endif
		float2 xy_delta;
		float2 pixel_xy;
		float pixel_distance;
		bool x_axis_major;	// major axis is x axis? abs(xy_delta.x) > abs(xy_delta.y).
		int4 previous_group;

		ComputeWavefrontExtents(inParameters, (int3)inGroupID, inGroupThreadID.x, xy_delta, pixel_xy, pixel_distance, x_axis_major, previous_group);

		// Read in the depth values (RenoDX: the first read's, the pixel's own, kept for the shadow)
		float first_sampling_depth = 0;
		float first_depth_thickness_scale = 1;
		float first_sample_distance = 1;

		const float direction = -inParameters.LightCoordinate.w;
		const float z_sign = inParameters.NearDepthValue > inParameters.FarDepthValue ? -1 : +1;

		int i;
		bool is_edge = false;
		bool skip_pixel = false;
		float2 write_xy = floor(pixel_xy);
#ifndef BEND_SSS_ALL_WRITES
		// RenoDX (R-621, round_notes plan_1117 designs\d8_bend_tile_ownership.md) [OURS: Bend writes floor(pixel_xy) with no
		// owner, bend_sss_gpu.h :267 / :481, so a pixel's value depended on the order of two groups]: a ring's waves start a pixel apart and converge towards the light, so two
		// groups of one dispatch can land on one pixel, and a GPU runs a dispatch's groups in any order: the pixel's
		// value (and occlusion from one writer, penumbra from the other) changed run to run. The thread yields where its
		// ring predecessor (same thread id) writes the same pixel; yields run strictly back along the ring, so the first
		// writer of each chain writes. Every return before the write depends on the pixel alone (the sky, the NaN
		// distance, the bounds), so a pixel's writers agree on writing it; but with BilinearSamplingOffsetMode a writer
		// reads its neighbour texel on the side of its own fraction, and a NaN there returns that writer alone (no surface
		// the game draws: accepted). A per-thread skip added later must count here. Test only: BEND_SSS_ALL_WRITES (every
		// writer, Bend's), BEND_SSS_OWNER_MUTANT (tw_screen_space_shadows case 16's CONTROLS).
		[branch] if (inParameters.UniqueWrites && previous_group.w != 0)
		{
			float2 previous_delta;
			float2 previous_xy;
			float previous_distance;
			bool previous_major;
			int4 previous_previous;
			ComputeWavefrontExtents(inParameters, previous_group.xyz, inGroupThreadID.x, previous_delta, previous_xy, previous_distance, previous_major, previous_previous);
			skip_pixel = all(floor(previous_xy) == write_xy);
		}
#if BEND_SSS_OWNER_MUTANT == 2
		// Test only (case 16, mutant B's CONTROL: must leave holes): also yield to the in-block successor (a 2-cycle).
		{
			const int towards_previous = all(previous_group.yz == inGroupID.yz) ? previous_group.x - inGroupID.x : ((inGroupID.x == 0) ? -1 : 1);
			const int next_x = inGroupID.x - towards_previous;
			[branch] if (inParameters.UniqueWrites && next_x >= 0 && next_x < WAVE_SIZE)
			{
				float2 next_delta;
				float2 next_xy;
				float next_distance;
				bool next_major;
				int4 next_previous;
				ComputeWavefrontExtents(inParameters, int3(next_x, inGroupID.yz), inGroupThreadID.x, next_delta, next_xy, next_distance, next_major, next_previous);
				skip_pixel = skip_pixel || all(floor(next_xy) == write_xy);
			}
		}
#endif
#endif
#if defined(BEND_SSS_LIGHT_FORM) && !defined(BEND_SSS_TEST_NO_CULL)
		// R-817 L1 (src: Bend's UseEarlyOut / EarlyOutPixel and its LDS early-out, bend_sss_gpu.h, in-tree :123-126, :274 and
		// :1027-1063 inside #if 0, Apache 2.0, made SM 5 with a groupshared vote, no wave ops; the per-light range test before the
		// march: Wicked Engine's screenspaceshadowCS, MIT, idea only) [OURS: the sphere test at the pixel this lane writes,
		// R_j over the light draws' match window, the slack: a lane may be dropped only where every draw that reads its bit
		// has no light; d_sssl_1205.md 2.2]: a lane whose written pixel lies beyond
		// the light's reach for every light draw that reads its bit writes nothing (its bit stays lit, which those draws
		// multiply by a falloff of 0), and a group with no lane in reach returns before its reads. A non-finite write_xy, a
		// NaN or infinite distance or an infinite radius (R_j is never NaN) keep the lane (today's path). Off-screen pixels and, in Bend's default sampling
		// mode, the sky and a NaN depth are out of reach (skipped): today's march writes none of them either.
		bool in_reach = any((asuint(write_xy) & 0x7f800000) == 0x7f800000);
		[branch] if (!in_reach && all(write_xy >= 0) && all(write_xy < inParameters.RenderSize))
		{
			const float depth = abs(inParameters.DepthTexture.Load(int3(write_xy, 0)));
			// The sky (the skip below, in Bend's default sampling mode): these lanes never write.
			[branch] if (inParameters.BilinearSamplingOffsetMode || abs(inParameters.FarDepthValue - depth) >= 1e-7)
			{
				const float2 ndc = (write_xy + 0.5) / inParameters.RenderSize * float2(2, -2) + float2(-1, 1);
				const float3 world = LightFormWorld(inParameters, ndc, depth);
	#ifdef BEND_SSS_TEST_REACH_MARGIN
				// Test only (the CONTROL: must fail the lit-output check): the reach moved by the margin, no slack.
				in_reach = !(distance(world, inParameters.LightCullCenter) > inParameters.LightCullRadius + BEND_SSS_TEST_REACH_MARGIN);
	#else
				const float depth_step = LIGHT_CULL_DEPTH_ULPS * 5.963264e-8;
				const float slack = LIGHT_CULL_SLACK_M + 1.0000301e-6 * (length(world) + length(inParameters.LightCullCenter))
				                    + max(distance(LightFormWorld(inParameters, ndc, depth + depth_step), world),
				                          distance(LightFormWorld(inParameters, ndc, depth - depth_step), world));
				// fxc makes !(a > b) a <= b, false for a NaN (not where the march is precise): its bits.
				const float nearest = distance(world, inParameters.LightCullCenter) - slack;
				in_reach = nearest <= inParameters.LightCullRadius || renodx::math::IsNaN(nearest);
	#endif
			}
		}
		// Its reads stay (other lanes sample them); no loop, no write.
		skip_pixel = skip_pixel || !in_reach;
		// The vote: Bend's LDS early-out with an atomic OR in place of its bool's same-value stores (fxc X3584).
		if (inGroupThreadID == 0)
			LightCullVote = 0;
		GroupMemoryBarrierWithGroupSync();
	#if BEND_SSS_LIGHT_MUTANT == 1
		// Test only (M1: must fail): the group culled when ANY lane is out.
		if (!in_reach)
			InterlockedOr(LightCullVote, 1u);
		GroupMemoryBarrierWithGroupSync();
		const bool group_culled = LightCullVote != 0;
	#else
		if (in_reach)
			InterlockedOr(LightCullVote, 1u);
		GroupMemoryBarrierWithGroupSync();
		const bool group_culled = LightCullVote == 0;
	#endif
	#ifdef BEND_SSS_LIGHT_CULL_NO_RETURN
		// F3's fallback (d_sssl_1205_final.md): no return before the later barriers; the culled group reads nothing and
		// every lane returns after them (skip_pixel).
		read_count = group_culled ? 0 : read_count;
	#else
		[branch] if (group_culled)
			return;
	#endif
#endif
#ifdef BEND_SSS_LIGHT_FORM
		// R-817 L2 [OURS: these samples change nothing, and Bend's own comment calls them overshoot to ignore, below]:
		// with NearLightShare 0 every entry from live_entries on is stored as 1e10 (its sample distance D0 - k <= 0, D0
		// lane 0's pixel distance, the same bits in every lane), and a 1e10 sample never lowers a minimum (its delta is at
		// least 31 against the shadow window's 1, Auto Thickness's 2 (m - 1) <= 30), nor changes an earlier sample's
		// (Auto Thickness's run carries forward only). Only lights in front of the camera (w > 0) march towards it.
		int live_entries = read_count * WAVE_SIZE;
	#if BEND_SSS_LIGHT_MUTANT == 4
		// Test only (M4: must fail on a torch behind the camera): the bound for w <= 0 too (w is +-1).
		[branch] if (inParameters.LightCoordinate.w != 0)
	#else
		[branch] if (inParameters.LightCoordinate.w > 0)
	#endif
		{
			float2 ring_delta;
			float2 ring_xy;
			float ring_distance;
			bool ring_major;
			int4 ring_previous;
			ComputeWavefrontExtents(inParameters, (int3)inGroupID, 0u, ring_delta, ring_xy, ring_distance, ring_major, ring_previous);
			// Only a finite D0 below 2^22, where its error stays below 1 (ftoi of NaN is 0): else today's reads.
			[branch] if (ring_distance >= 0 && ring_distance < 4194304)
				live_entries = clamp((int)floor(ring_distance) + 2, WAVE_SIZE, live_entries);
		}
	#if BEND_SSS_LIGHT_MUTANT == 2
		// Test only (M2: must fail word equality): a row too few.
		live_entries -= WAVE_SIZE;
	#endif
	#ifdef BEND_SSS_SCREEN_STEPS
		// Grid point j reads entries floor(j u / v) - 1 to + 2; from j_live on its entry is inert (1e10 fails one_surface,
		// the nearer entry is taken). Every lane's last point is at most j_live + 3 grid_p - 1, whose entry + 1 the rows
		// hold. In int: grid_base is a uint.
		const int j_live = (int)(((uint)live_entries * grid_v + grid_u - 1) / grid_u);
		#if BEND_SSS_LIGHT_MUTANT == 20
		// Test only (M2b: must fail after the LDS poison): the rows an entry short.
		read_count = min(read_count, (int)((((uint)j_live + 3 * grid_p - 1) * grid_u / grid_v + WAVE_SIZE) / WAVE_SIZE));
		#else
		read_count = min(read_count, (int)((((uint)j_live + 3 * grid_p - 1) * grid_u / grid_v + 1 + WAVE_SIZE) / WAVE_SIZE));
		#endif
	#else
		// The loops read whole quads up to entry live_entries + 2: the rows hold every entry up to it.
		#if BEND_SSS_LIGHT_MUTANT == 20
		// Test only (M2b: must fail after the LDS poison): the rows an entry short.
		read_count = min(read_count, (int)((uint)(live_entries + WAVE_SIZE + 1) / WAVE_SIZE));
		#else
		read_count = min(read_count, (int)((uint)(live_entries + WAVE_SIZE + 2) / WAVE_SIZE));
		#endif
	#endif
#endif
#ifdef BEND_SSS_EXTENDED
		// The groupshared samples' order runs along the ray: index thread + 1 + n lies n + 1 of these steps from the pixel.
		const float2 own_xy = pixel_xy;
		const float2 step_xy = xy_delta * direction / (float)WAVE_SIZE;
#endif

		[loop] for (i = 0; i < read_count; i++)
		{
			// We sample depth twice per pixel per sample, and interpolate with an edge detect filter
			// Interpolation should only occur on the minor axis of the ray - major axis coordinates should be at pixel centers
			float2 read_xy = floor(pixel_xy);
			float minor_axis = x_axis_major ? pixel_xy.y : pixel_xy.x;

			// If a pixel has been detected as an edge, then optionally (inParameters.IgnoreEdgePixels) don't include it in the shadow
			const float edge_skip = 1e20;	// if edge skipping is enabled, apply an extreme value/blend on edge samples to push the value out of range

			float2 depths;
			float bilinear = frac(minor_axis) - 0.5;

		#if USE_HALF_PIXEL_OFFSET
			read_xy += 0.5;
		#endif

		#if USE_UV_PIXEL_BIAS
			float bias = bilinear > 0 ? 1 : -1;
			float2 offset_xy = float2(x_axis_major ? 0 : bias, x_axis_major ? bias : 0);

			// HLSL enforces that a pixel offset is a compile-time constant, which isn't strictly required (and can sometimes be a bit faster)
			// So this fallback will use a manual uv offset instead
			depths.x = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, RenderDepthUV(inParameters, read_xy), 0);
			depths.y = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, RenderDepthUV(inParameters, read_xy + offset_xy), 0);
		#else
			int bias = bilinear > 0 ? 1 : -1;
			int2 offset_xy = int2(x_axis_major ? 0 : bias, x_axis_major ? bias : 0);

			depths.x = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, RenderDepthUV(inParameters, read_xy), 0);
			depths.y = inParameters.DepthTexture.SampleLevel(inParameters.PointBorderSampler, read_xy * inParameters.InvDepthTextureSize, 0, offset_xy);
		#endif

#ifdef BEND_SSS_LIGHT_CASTERS
			const bool light_caster = depths.x < 0;
			depths = abs(depths);
#endif
#ifdef BEND_SSS_EXTENDED
			// A banner's pixel: the depth its own draw left (InstallThin) is the scene's there (within its depth bias).
			bool thin_caster = false;
			if (inParameters.ThinCasters && !light_caster)
			{
				const float thin_depth = inParameters.ThinDepth.SampleLevel(inParameters.PointBorderSampler, RenderDepthUV(inParameters, read_xy), 0);
				const float remaining = abs(inParameters.FarDepthValue - depths.x);
				thin_caster = remaining > 1e-7 && abs(thin_depth - depths.x) <= 4e-7 + 2e-4 * remaining;
			}
#endif

			// Depth thresholds (bilinear/shadow thickness) are based on a fractional ratio of the difference between sampled depth and the far clip depth
			const float depth_thickness_scale = abs(inParameters.FarDepthValue - depths.x);

			// If depth variance is more than a specific threshold, then just use point filtering
			bool use_point_filter = abs(depths.x - depths.y) > depth_thickness_scale * inParameters.BilinearThreshold;

			float sampling_depth;
			float shadowing_depth;

			// Store for debug output when inParameters.DebugOutputEdgeMask is true
			if (i == 0) is_edge = use_point_filter;

			if (inParameters.BilinearSamplingOffsetMode)
			{
				bilinear = use_point_filter ? 0 : bilinear;
				//both shadow depth and starting depth are the same in this mode, unless shadow skipping edges
				sampling_depth = lerp(depths.x, depths.y, abs(bilinear));
				shadowing_depth = (inParameters.IgnoreEdgePixels && use_point_filter) ? edge_skip : sampling_depth;
			}
			else
			{
				// The pixel starts sampling at this depth
				sampling_depth = depths.x;

				float edge_depth = inParameters.IgnoreEdgePixels ? edge_skip : depths.x;
				// Any sample in this wavefront is possibly interpolated towards the bilinear sample
				// So use should use a shadowing depth that is further away, based on the difference between the two samples
				float shadow_depth = depths.x + abs(depths.x - depths.y) * z_sign;

				// Shadows cast from this depth
				shadowing_depth = use_point_filter ? edge_depth : shadow_depth;
			}

			// Store for later
			const float sample_distance = pixel_distance + (WAVE_SIZE * i) * direction;
			if (i == 0)
			{
				first_sampling_depth = sampling_depth;
				first_depth_thickness_scale = depth_thickness_scale;
				first_sample_distance = sample_distance;
			}

			// Write the shadow depth to LDS (Bend's second loop)
			{
				// Perspective correct the shadowing depth, in this space, all light rays are parallel
				float stored_depth = (shadowing_depth - inParameters.LightCoordinate.z) / sample_distance;

				if (i != 0)
				{
					// For pixels within sampling distance of the light, it is possible that sampling will
					// overshoot the light coordinate for extended reads. We want to ignore these samples
					// RenoDX: also those nearer the light's screen point than NearLightShare of the pixel's own distance (ATN,
					// Attila: lines towards the sun). Over open ground they came from the sky (below); behind a hill or a wood
					// low before the sun too few samples meet the caster there, and its shadow falls in lines too.
#ifdef BEND_SSS_EXTENDED
					stored_depth = sample_distance > inParameters.NearLightShare * first_sample_distance ? stored_depth : 1e10;
#else
					stored_depth = sample_distance > BEND_SSS_NEAR_LIGHT_SHARE * first_sample_distance ? stored_depth : 1e10;
#endif
				}
#ifndef BEND_SSS_TEST_FAR_CASTS	// Test only: Bend's own march, where the far plane casts.
				// RenoDX: the sky and the border past the screen cast nothing. Bend: a read past the screen must return "an invalid
				// value (e.g., FarDepthValue)"; that is the sun's own depth where the far plane is at infinity, but a wall at the far
				// plane where it is finite, which a ray to the sun passes behind near the sun's screen point: the ground was
				// shadowed in lines. [OURS OP-322: with FarFade nothing past FarFade.y casts, where no pixel receives (below):
				// Attila's campaign backdrop stands at 75% of the far plane.] A NaN depth stays one.
				if (abs(inParameters.FarDepthValue - depths.x) < 1e-7
				    || (inParameters.FarFade.y > inParameters.FarFade.x && inParameters.LightCoordinate.z > 1
				        && inParameters.LightCoordinate.z - 1 > inParameters.FarFade.y * (inParameters.LightCoordinate.z - depths.x)))
					stored_depth = 1e10;
#endif

				// Store the depth values in groupshared
				int idx = (i * WAVE_SIZE) + inGroupThreadID.x;
				DepthData[idx] = stored_depth;
#ifdef BEND_SSS_SCREEN_STEPS
				if (i == 0)
					own_stored = stored_depth;
#endif
#ifdef BEND_SSS_LIGHT_CASTERS
				// The contrast below turns this least delta into the caster's share of the light.
#ifdef BEND_SSS_EXTENDED
				// A banner's negative (its colour told apart from foliage's; above 0 for any ThinLight above 0, Contrast 1 up).
				LightData[idx] = thin_caster    ? -(1 - (1 - inParameters.ThinLight) / inParameters.ShadowContrast)
				                 : light_caster ? 1 - (1 - inParameters.CasterLight) / inParameters.ShadowContrast
				                                : 0;
#else
				LightData[idx] = light_caster ? 1 - (1 - inParameters.CasterLight) / inParameters.ShadowContrast : 0;
#endif
#endif
			}

			// Iterate to the next pixel along the ray. This will be WAVE_SIZE pixels along the ray...
			pixel_xy += xy_delta * direction;
		}

		// MTB-anton.korzhuk: disable as this requires Shader Model 6.0
#if 0
		// Using early out, and no debug mode is enabled?
		if (inParameters.UseEarlyOut && (inParameters.DebugOutputWaveIndex == false && inParameters.DebugOutputThreadIndex == false && inParameters.DebugOutputEdgeMask == false))
		{
			// read the depth of the pixel we are shadowing, and early-out
			// The compiler will typically rearrange this code to put it directly after the first depth read
			skip_pixel = EarlyOutPixel(inParameters, (int2)write_xy, first_sampling_depth);

			// are all threads in this wave out of bounds?
			bool early_out = WaveActiveAnyTrue(!skip_pixel) == false;

			// WaveGetLaneCount returns the hardware wave size
			if (WaveGetLaneCount() == WAVE_SIZE)
			{
				// Optimal case:
				// If each wavefront is just a single wave, then we can trivially early-out.
				if (early_out == true)
					return;
			}
			else
			{
				// This wavefront is made up of multiple small waves, so we need to coordinate them for all to early-out together.
				// Doing this can make the worst case (all pixels drawn) a bit more expensive (~15%), but the best-case (all early-out) is typically 2-3x better.
				LdsEarlyOut = true;

				GroupMemoryBarrierWithGroupSync();

				[branch] if (early_out == false)
					LdsEarlyOut = false;

				GroupMemoryBarrierWithGroupSync();

				[branch] if (LdsEarlyOut)
					return;
			}
		}
#endif

		// RenoDX: a pixel at the far plane (the sky) is no surface, and Bend's thickness scale there (its distance to the
		// far plane) is 0, which divides into garbage below: dark streaks in the sky (ATN). It keeps no shadow.
		skip_pixel = skip_pixel || (abs(inParameters.FarDepthValue - first_sampling_depth) < 1e-7);

#if defined(BEND_SSS_LIGHT_FORM) && defined(BEND_SSS_TEST_LDS_POISON)
		// Test only (R-817's LDS poison, d_sssl_1205_final.md N-1: stronger than a pre-dispatch's 0.0): every entry past the
		// rows read holds the thread's row 1 entry (a real depth of the ray, as a stale group's would be) and a solid
		// caster, so a loop reading past the rows (M2b) shadows where today's 1e10 does not.
		[branch] if (read_count > 0)
		{
			const int poison_entry = min(1, read_count - 1) * WAVE_SIZE + inGroupThreadID.x;
			const float poison = DepthData[poison_entry];
			[loop] for (int poison_row = read_count; poison_row < READ_COUNT; poison_row++)
			{
				DepthData[poison_row * WAVE_SIZE + inGroupThreadID.x] = poison;
	#ifdef BEND_SSS_LIGHT_CASTERS
				LightData[poison_row * WAVE_SIZE + inGroupThreadID.x] = 0;
	#endif
			}
		}
#endif
		// Sync wavefronts now groupshared DepthData is written
		GroupMemoryBarrierWithGroupSync();

#ifdef BEND_SSS_SCREEN_STEPS
		// apd_ O2 grid pass [OURS: the shared grid's, above] (designs\sss_aprime_cheaper.md 3.2), by every thread (its barriers) before the skipped
		// pixels return: point j into slot j + 2 in place, in rounds of a point a thread from the last. A point's position
		// is at most its index (grid_u <= grid_v), so its reads reach at most entry j + 2: a round's reads lie below every
		// slot an earlier round wrote, and its barrier keeps its own reads before its writes. The entries are dead after it.
		{
			const int rounds = (int)((grid_count + WAVE_SIZE - 1) / WAVE_SIZE);
#if BEND_SSS_STEP_CONTROL == 5
			// Test only (tw_screen_space_shadows case 11, W12's CONTROL): the rounds from the first, over entries later
			// rounds still read.
			[loop] for (int r = 0; r < rounds; r++)
#else
			[loop] for (int r = rounds - 1; r >= 0; r--)
#endif
			{
				const uint grid_point = (uint)r * WAVE_SIZE + (uint)inGroupThreadID.x;
				const uint j = min(grid_point, grid_count - 1);
				const uint position = j * grid_u;
				const uint a = position / grid_v;
				const uint rem = position - a * grid_v;
				// The entry's distance from this thread's own (deviation, arithmetic: A' took the lane's; consecutive
				// threads are consecutive pixels along the ray, ComputeWavefrontExtents). Nearer b in integers (deviation,
				// exactness: A''s float f >= 0.5, the same at the W tests' shares).
				const float2 value = GridValue(inParameters, (int)a, (float)rem / (float)grid_v, 2 * rem >= grid_v,
				                               first_sample_distance + (float)((int)a - inGroupThreadID.x) * direction, direction);
				GroupMemoryBarrierWithGroupSync();
				if (grid_point < grid_count)
				{
					DepthData[j + 2] = value.x;
#ifdef BEND_SSS_LIGHT_CASTERS
					LightData[j + 2] = value.y;
#endif
				}
			}
			GroupMemoryBarrierWithGroupSync();
		}
#endif

#ifdef BEND_SSS_BLOCK_SKIP
		// RenoDX block skip: each block's bounds, built by every thread by its index (before any return). A thread reads its
		// block in a skewed order: a warp's lanes 2p + q read banks 16q + ((k + p) & 15) (blocks of 32: (k + lane) & 31),
		// no bank conflicts. A block holding a non-finite depth gets -inf..+inf and is always marched (a minimum or maximum
		// would drop a NaN, which shadows today: max(NaN, light) is the light). Only for rays of BlockSkipQuads quads or more
		// (the main range's, the same in every lane of a dispatch: its sample counts): shorter rays run Bend's loop, without
		// the bounds and the barrier after them. RTX 5090 at 4K against Bend's loop (gate sse_e2_r2_a, 11-24, before S1's
		// tiers): plain slower at 57 quads, not at 67; FindThin (Coloured Shadows) at 15, not at 27; FindHit (Softer) at 32,
		// not at 57; the light mode (its pass with neither) at 117, not at 276 (its lanes march as few blocks as the sun's,
		// and their warps as few, on WARP).
		inParameters.MainQuads = (uint)max(inSampleCount - inParameters.FadeOutSamples - inParameters.HardShadowSamples + 3, 0) >> 2;
#if defined(BEND_SSS_TEST_SKIP_QUADS)
		const bool block_skip = inParameters.MainQuads >= BEND_SSS_TEST_SKIP_QUADS;
#elif defined(BEND_SSS_FIND)
		const bool block_skip = inParameters.MainQuads >= (uint)(inParameters.FindThin ? 24 : (inParameters.FindHit ? 40 : inParameters.BlockSkipQuads));
#else
		const bool block_skip = inParameters.MainQuads >= (uint)inParameters.BlockSkipQuads;
#endif
		// Without the block skip one block of 2^16 entries (past any ray's), never skipped: Bend's quads in Bend's order
		// (its bounds slot read, not built this dispatch, is left unused).
		inParameters.BlockShift = block_skip ? BEND_SSS_BLOCK_SHIFT : 16;
		inParameters.BlockCount = block_skip ? (uint)read_count * (WAVE_SIZE / BEND_SSS_BLOCK) : 0;
		[branch] if (block_skip)
		{
			[loop] for (uint block = (uint)inGroupThreadID; block < inParameters.BlockCount; block += WAVE_SIZE)
			{
				float low = asfloat(0x7f800000);
				float high = asfloat(0xff800000);
				bool finite = true;
				[unroll] for (uint k = 0; k < BEND_SSS_BLOCK; k++)
				{
					const float depth = DepthData[block * BEND_SSS_BLOCK + ((k + block * BEND_SSS_BLOCK / 32) & (BEND_SSS_BLOCK - 1))];
					low = min(low, depth);
					high = max(high, depth);
					finite = finite && (asuint(depth) & 0x7f800000) != 0x7f800000;
				}
				BlockLow[block] = finite ? low : asfloat(0xff800000);
				BlockHigh[block] = finite ? high : asfloat(0x7f800000);
			}
			GroupMemoryBarrierWithGroupSync();
		}

		// RenoDX: the sky and the pixels off the rendered part (render scale: writes there were out of bounds) return after
		// both barriers (the latter returned after the loops before the block skip). So does a NaN distance to the far
		// plane, as before: fxc compiled the sky's compare as "march where it is >= 1e-7" (a NaN fails it), and folds
		// negated compares, so the exponent's bits.
		if (skip_pixel || (asuint(inParameters.FarDepthValue - first_sampling_depth) & 0x7fffffff) > 0x7f800000
		    || any(int2(write_xy) < 0) || any(int2(write_xy) >= int2(inParameters.RenderSize)))
			return;
#else
		// If the starting depth isn't in depth bounds, then we don't need a shadow
		if (skip_pixel)
			return;
#endif

		float start_depth = first_sampling_depth;

		// lerp away from far depth by a tiny fraction?
		if (inParameters.UsePrecisionOffset)
			start_depth = lerp(start_depth, inParameters.FarDepthValue, -1.0 / 0xFFFF);

		// perspective correct the depth
		start_depth = (start_depth - inParameters.LightCoordinate.z) / first_sample_distance;

		// Start by reading the next value
#ifdef BEND_SSS_SCREEN_STEPS
		// apd_ O2: the lane's first point (exact: L q + p; else the nearest to A''s first sample) and its slot.
		const uint grid_base = ((uint)inGroupThreadID.x * grid_v + grid_u / 2) / grid_u + grid_p;
		int sample_index = (int)grid_base + 2;
#else
		int sample_index = inGroupThreadID.x + 1;
#endif
#ifdef BEND_SSS_LIGHT_FORM
		// R-817 L2: the lane's samples up to the first inert one, rounded up to the loops' fours (all inert past it).
	#ifdef BEND_SSS_SCREEN_STEPS
		// Its points before j_live (none where its first is past it; grid_base is a uint).
		const int live_points = (j_live > (int)grid_base) ? (int)(((uint)j_live - grid_base + grid_p - 1) / grid_p) : 0;
		const int live_samples = clamp((live_points + 3) & ~3, 0, inSampleCount);
	#else
		const int live_samples = clamp((live_entries - sample_index + 3) & ~3, 0, inSampleCount);
	#endif
	#ifdef BEND_SSS_BLOCK_SKIP
		// The block loop and BlockQuads clip by the lane's main quads (block_skip and BlockCount above, uniform).
		inParameters.MainQuads = min(inParameters.MainQuads, (uint)max(live_samples - inParameters.HardShadowSamples + 3, 0) >> 2);
	#endif
#endif

		float4 shadow_value = 1;
		float hard_shadow = 1;

		// This is the inverse of how large the shadowing window is for the projected sample data. 
		// All values in the LDS sample list are scaled by 1.0 / sample_distance, such that all light directions become parallel.
		// The multiply by sample_distance[0] here is to compensate for the projection divide in the data.
		// The 1.0 / inParameters.SurfaceThickness is to adjust user selected thickness. So a 0.5% thickness will scale depth values from [0,1] to [0,200]. The shadow window is always 1 wide.
		// 1.0 / depth_thickness_scale[0] is because SurfaceThickness is percentage of remaining depth between the sample and the far clip - not a percentage of the full depth range.
		// The min() function is to make sure the window is a minimum width when very close to the light. The +direction term will bias the result so the pixel at the very center of the light is either fully lit or shadowed
		// RenoDX render scale (deviation from Bend's line, O-SS5 F6): the distance in the minimum in screen pixels (Bend's own
		// pixels at 100%), so the widened window keeps its radius on screen.
#if !defined(BEND_SSS_SCREEN_STEPS) || BEND_SSS_STEP_CONTROL == 2
		// Bend's (test only with BEND_SSS_SCREEN_STEPS: tw_screen_space_shadows case 11, W6's numbers, the distance in
		// render pixels).
		float depth_scale = min(first_sample_distance + direction, 1.0 / inParameters.SurfaceThickness) * first_sample_distance / first_depth_thickness_scale;
#else
		float depth_scale = min(first_sample_distance / inParameters.ScreenStep + direction, 1.0 / inParameters.SurfaceThickness) * first_sample_distance / first_depth_thickness_scale;
#endif

		start_depth = start_depth * depth_scale - z_sign;

#ifdef BEND_SSS_BLOCK_SKIP
		// RenoDX FarFade (below, the same expression), known before the loops: where it is 1 they are skipped. The result
		// is then exactly 1 whatever they find (lerp(x, 1, 1) for x in [0, 1]) and the banners' weight 0, as with them.
		float far_fade = 0;
		if (inParameters.FarFade.y > inParameters.FarFade.x && inParameters.LightCoordinate.z > 1)
			far_fade = smoothstep(inParameters.FarFade.x, inParameters.FarFade.y,
			                      (inParameters.LightCoordinate.z - 1) / (inParameters.LightCoordinate.z - first_sampling_depth));
#endif
#ifdef BEND_SSS_TEST_COUNTERS
		// 0 lanes marched, 1 of them with depth_scale <= 0, 2 their blocks, 3 those skipped, 4 samples within the window in
		// skipped blocks (false skips; 8 of them in lanes with depth_scale <= 0), 5 quads marched of 6 in the main ranges, 7
		// lanes FarFade skipped, 9 samples in skipped blocks within 1e-3 past the window's edge (|offset| < 1.001, the false
		// skips too), 10 samples within the window in lanes with depth_scale <= 0 (in any block: what a sign-blind block
		// test could misjudge), 11 lanes marched by Bend's loop (fewer quads than BlockSkipQuads: one block each, none
		// skipped).
		uint ignored;
		if (far_fade >= 1)
			BendTestCounters.InterlockedAdd(28, 1, ignored);
#endif

#ifdef BEND_SSS_EXTENDED
		// RenoDX extended: Bend's three loops 4 samples at a time (the caller's counts multiples of 4, twattila's sss_bend
		// rounds them: the same minimums into the same lanes), each sample's delta from ExtendedDeltas.
		ExtendedState state;
		state.run_start = 0;
#ifdef BEND_SSS_SCREEN_STEPS
		state.previous_depth = own_stored * depth_scale;
#else
		state.previous_depth = DepthData[sample_index - 1] * depth_scale;
#endif
		state.previous_step = 0;
		state.hit = -1;
		state.thin = -1;
		state.thin_weight = 0;
#ifdef BEND_SSS_FIND_LAST
		state.fade_out = 0;
#endif
#endif
#ifdef BEND_SSS_BLOCK_SKIP
		[branch] if (far_fade < 1)
#endif
		{
#ifdef BEND_SSS_EXTENDED
	#ifdef BEND_SSS_LIGHT_FORM
			[loop] for (i = 0; i < min(inParameters.HardShadowSamples, live_samples); i += 4)
	#else
			[loop] for (i = 0; i < inParameters.HardShadowSamples; i += 4)
	#endif
			{
				const float4 depth_delta = ExtendedDeltas(inParameters, state, i, sample_index, start_depth, depth_scale, z_sign);
				hard_shadow = min(hard_shadow, min(min(depth_delta.x, depth_delta.y), min(depth_delta.z, depth_delta.w)));
			}
	#ifdef BEND_SSS_LIGHT_FORM
			// R-817 L3 (the fh_ test twin, BEND_SSS_LIGHT_FIRST_HIT): set where the lane's bit is decided and the loops left.
			bool light_decided = false;
	#endif
#ifdef BEND_SSS_BLOCK_SKIP
			// RenoDX block skip: as BendLoops' main loop.
			uint next_quad = 0;
			[loop] for (uint block = (1 + (uint)inParameters.HardShadowSamples) >> inParameters.BlockShift;
			            (block << inParameters.BlockShift) < WAVE_SIZE + (uint)inParameters.HardShadowSamples + 4 * inParameters.MainQuads; block++)
			{
				uint quad_begin;
				uint quad_end;
				if (!BlockQuads(inParameters, block, sample_index, start_depth, depth_scale, next_quad, quad_begin, quad_end))
					continue;
				[loop] for (uint quad = quad_begin; quad < quad_end; quad++)
				{
					i = inParameters.HardShadowSamples + 4 * (int)quad;
					shadow_value = min(shadow_value, ExtendedDeltas(inParameters, state, i, sample_index, start_depth, depth_scale, z_sign));
				}
				next_quad = quad_end;
	#if defined(BEND_SSS_LIGHT_FORM) && defined(BEND_SSS_LIGHT_FIRST_HIT)
				// R-817 L3: after each block marched.
				[branch] if (LightFirstHit(inParameters, hard_shadow, shadow_value))
				{
					light_decided = true;
					break;
				}
	#endif
			}
#else
			// Bend's loop: Auto Thickness's runs need every sample (and BEND_SSS_NO_SKIP's builds are the old code).
	#ifdef BEND_SSS_LIGHT_FORM
			[loop] for (i = inParameters.HardShadowSamples; i < min(inSampleCount - inParameters.FadeOutSamples, live_samples); i += 4)
	#else
			[loop] for (i = inParameters.HardShadowSamples; i < inSampleCount - inParameters.FadeOutSamples; i += 4)
	#endif
			{
				shadow_value = min(shadow_value, ExtendedDeltas(inParameters, state, i, sample_index, start_depth, depth_scale, z_sign));
	#if defined(BEND_SSS_LIGHT_FORM) && defined(BEND_SSS_LIGHT_FIRST_HIT)
				// R-817 L3: every 8 quads.
				[branch] if ((((i - inParameters.HardShadowSamples) >> 2) & 7) == 7 && LightFirstHit(inParameters, hard_shadow, shadow_value))
				{
					light_decided = true;
					break;
				}
	#endif
			}
#endif
	#ifdef BEND_SSS_LIGHT_FORM
			// The fade weights keep their places; none once L3 decided the lane.
			[loop] for (int fade = 0; fade < (light_decided ? 0 : min(inParameters.FadeOutSamples, live_samples - (inSampleCount - inParameters.FadeOutSamples))); fade += 4)
	#else
			[loop] for (int fade = 0; fade < inParameters.FadeOutSamples; fade += 4)
	#endif
			{
				const float4 fade_out = (float4)(fade + int4(1, 2, 3, 4)) / (float)(inParameters.FadeOutSamples + 1) * 0.75;
#ifdef BEND_SSS_FIND_LAST
				state.fade_out = fade_out;
#endif
				const float4 depth_delta = ExtendedDeltas(inParameters, state, inSampleCount - inParameters.FadeOutSamples + fade, sample_index,
				                                          start_depth, depth_scale, z_sign);
				shadow_value = min(shadow_value, depth_delta + fade_out);
			}
#else
#if defined(BEND_SSS_SCREEN_STEPS) && defined(BEND_SSS_LIGHT_CASTERS)
			// apd_ O2d (designs\sss_aprime_cheaper.md 2, rank (3)) [OURS: Bend has no light casters; off, his loops alone]:
			// Light Through Foliage 0 (CasterLight, the host's g_sss_foliage_light) means sss_depth marks no depth negative (its g_sss_foliage_light > 0 test; Tales' host its own
			// depth, none negative), so every LightData entry is 0 and its max() changes no delta: Bend's loops without the light
			// reads then (a uniform branch, exact). The hosts' side: sss_depth.cs_5_0.hlsl, talesofarise_dlss/ue_screen_space_shadows.hpp.
			[branch] if (!(inParameters.CasterLight > 0))
				BendLoops(inParameters, sample_index, inSampleCount, start_depth, depth_scale, false, i, hard_shadow, shadow_value);
			else
#endif
				BendLoops(inParameters, sample_index, inSampleCount, start_depth, depth_scale, true, i, hard_shadow, shadow_value);
#endif
#ifdef BEND_SSS_TEST_COUNTERS
			BendTestCounters.InterlockedAdd(0, 1, ignored);
			BendTestCounters.InterlockedAdd(4, (depth_scale <= 0) ? 1 : 0, ignored);
			BendTestCounters.InterlockedAdd(8, BendTestCounts.x, ignored);
			BendTestCounters.InterlockedAdd(12, BendTestCounts.y, ignored);
			BendTestCounters.InterlockedAdd(16, BendTestCounts.z, ignored);
			BendTestCounters.InterlockedAdd(20, BendTestCounts.w, ignored);
			BendTestCounters.InterlockedAdd(24, inParameters.MainQuads, ignored);
			BendTestCounters.InterlockedAdd(32, (depth_scale <= 0) ? BendTestCounts.z : 0, ignored);
			BendTestCounters.InterlockedAdd(36, BendTestNear, ignored);
			BendTestCounters.InterlockedAdd(40, BendTestFlippedInside, ignored);
			BendTestCounters.InterlockedAdd(44, block_skip ? 0 : 1, ignored);
#endif
		}
#ifdef BEND_SSS_EXTENDED
		const int hit = state.hit;
		const int thin_hit = state.thin;
		float thin_weight = state.thin_weight;
#endif

		// Apply the contrast value.
		// A value of 0 indicates a sample was exactly matched to the reference depth (and the result is fully shadowed)
		// We want some boost to this range, so samples don't have to exactly match to produce a full shadow. 
		shadow_value = saturate(shadow_value * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));
		hard_shadow = saturate(hard_shadow * (inParameters.ShadowContrast) + (1 - inParameters.ShadowContrast));

		float result = 0;

		// Take the average of 4 samples, this is useful to reduces aliasing noise in the source depth, especially with long shadows.
		result = dot(shadow_value, 0.25);

		// If the first samples are always producing a hard shadow, then compute this value separately.
		result = min(hard_shadow, result);

#ifndef BEND_SSS_BLOCK_SKIP
		// RenoDX render scale: off-screen pixels are skipped (writes there were out of bounds).
		if (any(int2(write_xy) < 0) || any(int2(write_xy) >= int2(inParameters.RenderSize))) return;
#endif

		// RenoDX FarFade: the pixel's distance as a share of the far plane's, (depth_inf - 1) / (depth_inf - depth) with
		// depth_inf the projection's depth at infinity (the light's z). Far away a screen-space shadow resolves nothing, and Attila's
		// campaign backdrop (the clouds past the map's edge, three quarters of the way out, its depth nearer towards the
		// top) shadowed itself (ATN debug21).
		if (inParameters.FarFade.y > inParameters.FarFade.x && inParameters.LightCoordinate.z > 1)
		{
			const float distance_share = (inParameters.LightCoordinate.z - 1) / (inParameters.LightCoordinate.z - first_sampling_depth);
			result = lerp(result, 1, smoothstep(inParameters.FarFade.x, inParameters.FarFade.y, distance_share));
#ifdef BEND_SSS_EXTENDED
			thin_weight *= 1 - smoothstep(inParameters.FarFade.x, inParameters.FarFade.y, distance_share);
#endif
		}

		// Add shadowmap data
		result = min(ReadShadowMap(write_xy), result);

		//write the result
		{
			if (inParameters.DebugOutputEdgeMask)
				result = is_edge ? 1 : 0;
			if (inParameters.DebugOutputThreadIndex)
				result = (inGroupThreadID / (float)WAVE_SIZE);
			if (inParameters.DebugOutputWaveIndex)
				result = frac(inGroupID.x / (float)WAVE_SIZE);
#ifdef BEND_SSS_TEST_WRITES
			{
				// Test harness only (the block skip case): each pass's pixel's writes past the counters, 6 words the same in
				// any order (waves can write a pixel twice): their count, the sum and the largest of the shadow term's bits
				// and of their complement (its least: the term is never negative); extended, the sums of what WriteExtended
				// reads: FindHit's sample where the term is under 1, the banner sample and its weight where it
				// counts.
				const uint slot = 64 + 24 * ((BendTestPass * (uint)inParameters.FullSize.y + (uint)write_xy.y) * (uint)inParameters.FullSize.x
				                             + (uint)write_xy.x);
				uint written;
				BendTestCounters.InterlockedAdd(slot, 1, written);
				BendTestCounters.InterlockedAdd(slot + 4, asuint(result), written);
				BendTestCounters.InterlockedMax(slot + 16, asuint(result), written);
				BendTestCounters.InterlockedMax(slot + 20, ~asuint(result), written);
#ifdef BEND_SSS_EXTENDED
				BendTestCounters.InterlockedAdd(slot + 8, (result < 1) ? (uint)(hit + 2) * 0x9E3779B1u : 0, written);
				BendTestCounters.InterlockedAdd(slot + 12, (thin_hit >= 0 && thin_weight > 0) ? (uint)(thin_hit + 2) * 0x9E3779B1u + asuint(thin_weight) : 0,
				                                written);
#endif
			}
#endif
#ifdef BEND_SSS_TEST_DISPATCH_WRITES
			{
				// Test harness only (case 16): each pixel's writes in each dispatch (BendTestDispatch), 16 bits each, 4
				// words a pixel past the counters.
				uint written;
				BendTestCounters.InterlockedAdd(64 + 16 * ((uint)write_xy.y * (uint)inParameters.FullSize.x + (uint)write_xy.x) + 4 * (BendTestDispatch >> 1),
				                                1u << (16 * (BendTestDispatch & 1)), written);
			}
#endif
#ifdef BEND_SSS_OCCLUSION
			// RenoDX (Attila, twattila/screen_space_shadows.hpp): the occlusion, 1 - the shadow term, so the texture's
			// unwritten (cleared) or unbound value 0 leaves the light as it was.
			result = 1 - result;
#endif

			// Asking the GPU to write scattered single-byte pixels isn't great,
			// But thankfully the latency is hidden by all the work we're doing...
#ifdef BEND_SSS_EXTENDED
			ExtendedResult extended;
			extended.hit = hit >= 0;
			// RenoDX render scale: a sample's position along the ray in render pixels (step_xy's).
#if !defined(BEND_SSS_SCREEN_STEPS) || BEND_SSS_STEP_CONTROL == 3
			// One render pixel a sample (test only with BEND_SSS_SCREEN_STEPS: tw_screen_space_shadows case 11, W8's
			// CONTROL).
			extended.hit_xy = own_xy + (float)(hit + 1) * step_xy;
			extended.thin_xy = own_xy + (float)(thin_hit + 1) * step_xy;
#else
			// apd_ O2: its grid point's position past the lane's own read.
			extended.hit_xy = own_xy + ((float)((grid_base + (uint)hit * grid_p) * grid_u) / (float)grid_v - (float)inGroupThreadID.x) * step_xy;
			extended.thin_xy = own_xy + ((float)((grid_base + (uint)thin_hit * grid_p) * grid_u) / (float)grid_v - (float)inGroupThreadID.x) * step_xy;
#endif
			extended.thin = thin_hit >= 0 && thin_weight > 0;
			extended.thin_weight = thin_weight;
			extended.depth = first_sampling_depth;
			WriteExtended(inParameters, (int2)write_xy, result, extended);
#else
#if defined(BEND_SSS_OCCLUSION) && !defined(BEND_SSS_TEST_UNROUNDED)
			// RenoDX (R-620): the hosts' masks are R8_UNORM, and Bend's 4-tap average can land exactly between two codes
			// (0.5: 127.5), where the float-to-unorm conversion may round either way (D3D11 allows 0.6 ULP: the RTX 5090
			// wrote 127, WARP 128). Written as the nearest code (round: to even at a tie), the same on every GPU. Test
			// harness only: BEND_SSS_TEST_UNROUNDED leaves it out (test/tw_screen_space_shadows run.ps1's byte checks).
			result = round(result * 255) / 255;
#endif
			inParameters.OutputTexture[(int2)write_xy] = result;
#ifdef BEND_SSS_RACE_MAP
			RaceRecord((int2)write_xy, result, -1, -1);
#endif
#endif
		}
	}

#endif // macro check

#endif
