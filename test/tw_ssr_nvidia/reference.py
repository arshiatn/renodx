# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""tw_ssr_nvidia's reference: NVIDIA's own march and blur (RTXPT's intro sample), read from the SDK folder, patched in memory
and compiled as cs_5_0 into <out>. Nothing of her text is written anywhere or printed: only the compiled shaders.
usage: python -I reference.py <RTXPT's Rtxpt folder> <Donut's include folder> <out folder>
Patches, each found exactly once:
  the push constants a constant buffer (cs_5_0 has none); the one two-way choice as ?: (no HLSL 2021 there);
  the light at the hit: one read of the light texture in place of her lighting of the G-buffer;
  no confidence where the hit's pixel is the sky (depth 0) [F9];
  the ray's start off the surface, as her path tracer's bounces have it (IntroPathTracer.hlsl:384), on the line she marches too;
  hers_aside alone (a report): the ray's start on the screen and its depth one float step on; hers_strict (a report): her march
  compiled without the optimizer: what rounding alone moves in it;
  hers_jitter alone: the projection's offset, which she leaves out, in her two projections (in two words she does not read);
  the blur: her cut of the light to 0 .. 1 is at least 0 alone [F4].
hers_table: her program of the strength's table (BRDFLUTGenerator.hlsl) as it is, its constants a constant buffer; hers_table_kept: the root of its
  half vector's sine kept at 0 or above (a cosine that rounds to over 1 loses the draw).
"""
import ctypes
import re
import sys

SDK, DONUT, OUT = sys.argv[1:4]


def read(path):
    with open(path, encoding='utf-8-sig', errors='replace') as file:
        return file.read()


def block(text, head):
    """The function or struct whose first line holds `head`, to its closing brace's line."""
    assert text.count(head) >= 1, head
    start = text.rfind('\n', 0, text.index(head)) + 1
    at, depth = text.index('{', start), 0
    while True:
        depth += {'{': 1, '}': -1}.get(text[at], 0)
        at += 1
        if depth == 0:
            return text[start:text.index('\n', at)] + '\n'


def once(text, pattern, new):
    text, count = re.subn(pattern, lambda _: new, text, flags=re.S)
    assert count == 1, (count, pattern)
    return text


intro = SDK + '/Shaders/IntroSample/'
passes = read(intro + 'SSRPasses.hlsl')
common = read(intro + 'IntroSampleCommon.hlsli')
noise = read(SDK + '/Shaders/PathTracer/Utils/NoiseAndSequences.hlsli')
geometry = read(SDK + '/Shaders/PathTracer/Utils/Geometry.hlsli')
brdf = read(DONUT + '/donut/shaders/brdf.hlsli')
utils = read(DONUT + '/donut/shaders/utils.hlsli')
buffers = read(SDK + '/Shaders/SampleConstantBuffer.h')

table = read(SDK + '/Lighting/Distant/BRDFLUTGenerator.hlsl')
table_shader = table[table.index('ConstantBuffer<BRDFLUTConstants>'):table.index('#endif', table.index('ConstantBuffer<BRDFLUTConstants>'))]
table_shader = once(table_shader, r'ConstantBuffer<BRDFLUTConstants>\s*g_BRDFConst\s*:[^;]*;', 'cbuffer push : register(b0) { BRDFLUTConstants g_BRDFConst; };')

shared = ('#define M_PI 3.14159265358979\n#define K_PI M_PI\n#define SSR_THREADS 8\n#define uint32_t uint\n'
          '#pragma pack_matrix(row_major)\nfloat square(float x) { return x * x; }\n')
shared += block(utils, 'octToNdirSigned(') + block(utils, 'octToNdirUnorm32(')
for name in ('uint Hash32( uint', 'uint Hash32Combine(', 'float Hash32ToFloat(uint hash)'):
    shared += block(noise, name)
shared += block(common, 'struct RNGState') + block(geometry, 'BranchlessONB(')
shared += block(brdf, 'ImportanceSampleGGX_VNDF(float2')
for name in ('SmithGGX_G1_denom(', 'SmithGGX_G2_over_G1v(', 'VNDF_SpecularBRDF(', 'SampleVNDF('):
    shared += block(common, name)

blur_start = passes.index('ConstantBuffer<SSRBlurConstants>')
march = passes[passes.index('ConstantBuffer<SSRPushConstants>'):blur_start]
blur = passes[blur_start:passes.index('#endif', blur_start)]
march = once(march, r'ConstantBuffer<SSRPushConstants>\s*g_SSR\s*:[^;]*;', 'cbuffer push : register(b0) { SSRPushConstants g_SSR; };')
march = once(march, r'select\([^)]*\)', '(dir > 0 ? 1 : 0)')
march = once(march, r'packedNormal =[^;]*\bhitPixel\b.*?= diffuse \+[^;]*;',
             'reflectionColor = t_SSR_BaseColor[hitPixel].xyz;\nif (t_SSR_Depth[hitPixel] <= 0) confidence = 0;')
march = once(march, r'(?<=rayStart = )viewPos', 'viewPos + viewNormal * max(1e-3 * length(viewPos), 1e-4)')
march = once(march, r'(?<=rayEnd = )viewPos', 'rayStart')
march = once(march, r'(?<=startUV = )[^;]*', 'SSR_ProjectToScreen(rayStart)')
march = once(march, r'(?<=lerp\()depth(?=, end)', 'SSR_GetProjectedDepth(rayStart)')
blur = once(blur, r'ConstantBuffer<SSRBlurConstants>\s*g_SSRBlurConst\s*:[^;]*;', 'cbuffer push : register(b0) { SSRBlurConstants g_SSRBlurConst; };')
blur = once(blur, r'saturate\((?=sample)', 'max(0, ')

OFFSET = 'float2(g_SSR.projParams.w, g_SSR.screenAndParams.w)'
to_view, to_screen = block(march, 'SSR_GetViewPosition('), block(march, 'SSR_ProjectToScreen(')
flip = r'ndc\.y = -[^;]*;'
jittered = march.replace(to_view, once(to_view, flip, 'ndc.y *= -1; ndc -= ' + OFFSET + ';'))
jittered = jittered.replace(to_screen, once(to_screen, flip, 'ndc += ' + OFFSET + '; ndc.y *= -1;'))

compiler = ctypes.WinDLL('d3dcompiler_47.dll')


def method(pointer, index, result):
    table = ctypes.cast(ctypes.cast(pointer, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
    return ctypes.WINFUNCTYPE(result, ctypes.c_void_p)(table[index])(pointer)


def build(name, text, entry, flags=1 << 15):
    code, errors = ctypes.c_void_p(), ctypes.c_void_p()
    data = text.encode()
    result = compiler.D3DCompile(data, ctypes.c_size_t(len(data)), name.encode(), None, None, entry.encode(), b'cs_5_0', flags, 0,
                                 ctypes.byref(code), ctypes.byref(errors))
    if result != 0:
        message = ctypes.string_at(method(errors, 3, ctypes.c_void_p)).decode(errors='replace') if errors else ''
        sys.exit('%s: 0x%08X %s' % (name, result & 0xFFFFFFFF, re.sub(r"'[^']{40,}'", "'...'", message)[:400]))
    with open('%s/%s.cso' % (OUT, name), 'wb') as file:
        file.write(ctypes.string_at(method(code, 3, ctypes.c_void_p), method(code, 4, ctypes.c_size_t)))
    print(name, 'compiled')


table_head = ('#define K_2PI 6.28318530717958647693\n' + block(table, 'struct BRDFLUTConstants') + block(noise, 'RadicalInverse_VdC(uint')
              + block(noise, 'Hammersley(uint'))
build('hers_table', table_head + table_shader, 'main')
build('hers_table_kept', table_head + once(table_shader, r'(?<=sinTheta = sqrt)\([^;]*\)', '(saturate(1.0 - cosTheta * cosTheta))'), 'main')
march_head = shared + block(buffers, 'struct SSRPushConstants')
build('hers', march_head + march, 'SSRCS')
aside = once(march, r'(?<=startUV = )[^;]*', 'SSR_ProjectToScreen(rayStart) + 6e-8')
aside = once(aside, r'(?<=lerp\()SSR_GetProjectedDepth\(rayStart\)(?=, end)', 'SSR_GetProjectedDepth(rayStart) * 1.0000001')
build('hers_aside', march_head + aside, 'SSRCS')
build('hers_strict', march_head + march, 'SSRCS', 1 << 2 | 1 << 13)
build('hers_jitter', march_head + jittered, 'SSRCS')
build('hers_blur', shared + 'SamplerState s_MaterialSampler : register(s0);\n' + block(buffers, 'struct SSRBlurConstants') + blur, 'SSRBlurCS')
