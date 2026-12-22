// battlefog inscattering_transmittance (the sun's shadows fetch4, pcf or software; E2BCC579, gather 4.1, binds the same):
// battlefog00 with this build's slots, drawn under Fog Shadows alone.
#define FOG_BUILD_SLOTS 1
#define FOG_CB_SHADOW b7
#define FOG_CB_LIGHTING b2
#define FOG_CB_FOG b3
#define FOG_S_SHADOW s5
#define FOG_S_NOISE s1
#define FOG_T_BAKED t20
#define FOG_T_BAKED_DIRECTIONS t21
#define FOG_T_SHADOW t22
#define FOG_T_DEPTH_MS t2
#define FOG_T_DEPTH t3
#define FOG_T_NOISE t4
#define FOG_T_DISTANCE t5
#define FOG_T_SUN_POSITION t6
#include "./battlefog00_0x598C59F3.ps_5_0.hlsl"
