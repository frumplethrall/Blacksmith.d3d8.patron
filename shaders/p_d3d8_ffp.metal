// The engine's fixed-function pipeline as one uniform-driven Metal shader pair.
//
// API-neutral: plugins describe state with engine::FfpState and vertex input
// with engine::VertexLayout; the engine packs both into the uniforms below.
// Uniform layouts: ffp_uniforms_shared.h, shared with the C++ packer (16-byte vectors only).
// Bindings:
//   vertex   buffer(0..7)  D3D vertex streams 0..7 (raw bytes, fetched by declaration)
//   vertex   buffer(16)    FfpVertexUniforms
//   vertex   buffer(19)    FfpBlendMatrix[] (vertex blending palette; read only while blending)
//   fragment buffer(16)    FfpFragmentUniforms
//   fragment buffer(30)    mtlhal sampler table (sampler i = D3D stage i)
//   fragment texture(0..7) 2D texture of stage i; texture(8..15) cube texture of stage i;
//            texture(16..23) border coverage of stage i; texture(24..31) volume (3D) texture of stage i
//
// Direct3D fixed-function conventions reproduced (references: D3D8/9 docs, DXVK, wined3d):
//   * row-vector matrices: a D3DMATRIX copied verbatim gives M * v == v * D3D
//   * missing vertex components default to (0, 0, 0, 1); D3DCOLOR is BGRA bytes
//   * lighting per D3D8: material sources, global ambient, directional / point /
//     spot lights with range, attenuation and falloff, optional specular
//   * texture coordinates padded before transforms: (u) -> (u,1,0,0),
//     (u,v) -> (u,v,1,0), (u,v,w) -> (u,v,w,1)
//   * stages run in order; CURRENT starts as DIFFUSE, TEMP as 0
#include <metal_stdlib>
using namespace metal;

// ---------------------------------------------------------------------------
// Uniforms: one definition with the C++ packer (ffp_uniforms_shared.h)
// ---------------------------------------------------------------------------
#include "p_d3d8_shader_abi.h"

static_assert(sizeof(FfpBlendMatrix) == 128u, "FfpBlendMatrix size mismatch");
static_assert(sizeof(FfpLightUniform) == 112u, "FfpLightUniform size mismatch");
static_assert(sizeof(FfpVertexUniforms) == 2352u, "FfpVertexUniforms size mismatch");
static_assert(sizeof(FfpFragmentUniforms) == 496u, "FfpFragmentUniforms size mismatch");


// engine::VertexRegister
constant uint kRegPosition = 0;
constant uint kRegBlendWeight = 1;
constant uint kRegBlendIndices = 2;
constant uint kRegNormal = 3;
constant uint kRegPointSize = 4;
constant uint kRegDiffuse = 5;
constant uint kRegSpecular = 6;
constant uint kRegTexCoord0 = 7;
constant uint kRegPosition2 = 15;
constant uint kRegNormal2 = 16;

// ---------------------------------------------------------------------------
// Vertex fetch
// ---------------------------------------------------------------------------
struct Streams {
  device const uchar* s0;
  device const uchar* s1;
  device const uchar* s2;
  device const uchar* s3;
  device const uchar* s4;
  device const uchar* s5;
  device const uchar* s6;
  device const uchar* s7;
};

static device const uchar* stream_ptr(thread const Streams& st, uint index) {
  switch (index) {
    case 0: return st.s0;
    case 1: return st.s1;
    case 2: return st.s2;
    case 3: return st.s3;
    case 4: return st.s4;
    case 5: return st.s5;
    case 6: return st.s6;
    default: return st.s7;
  }
}

static float rd_f(device const uchar* p) { return *((device const float*)p); }
static float rd_s16(device const uchar* p) { return float(*((device const short*)p)); }

// Fetches register `reg` for vertex `vid`; absent registers return `def`.
static float4 fetch(constant FfpVertexUniforms& u, thread const Streams& st, uint reg, uint vid, float4 def) {
  uint4 e = u.element[reg];
  if (e.x == 0) return def;
  uint stream = e.y;
  uint stride = u.stride[stream >> 2][stream & 3];
  device const uchar* p = stream_ptr(st, stream) + vid * stride + e.z;
  switch (e.w) {
    case 0: return float4(rd_f(p), 0.0, 0.0, 1.0);                                       // FLOAT1
    case 1: return float4(rd_f(p), rd_f(p + 4), 0.0, 1.0);                               // FLOAT2
    case 2: return float4(rd_f(p), rd_f(p + 4), rd_f(p + 8), 1.0);                       // FLOAT3
    case 3: return float4(rd_f(p), rd_f(p + 4), rd_f(p + 8), rd_f(p + 12));              // FLOAT4
    case 4: return float4(float(p[2]), float(p[1]), float(p[0]), float(p[3])) / 255.0;    // D3DCOLOR (BGRA)
    case 5: return float4(float(p[0]), float(p[1]), float(p[2]), float(p[3]));           // UBYTE4
    case 6: return float4(rd_s16(p), rd_s16(p + 2), 0.0, 1.0);                           // SHORT2
    default: return float4(rd_s16(p), rd_s16(p + 2), rd_s16(p + 4), rd_s16(p + 6));      // SHORT4
  }
}

static bool has_reg(constant FfpVertexUniforms& u, uint reg) { return u.element[reg].x != 0; }

// ---------------------------------------------------------------------------
// Vertex stage
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Pipeline specialization (function constants, see engine::ShaderKey). The
// engine specializes every pipeline; with none set, these shaders are the
// general ones (all outputs, a dynamic light count).
//   0 kSpecTexcoords  texture coordinate sets the fragment stage reads (0-8);
//                     the rest are neither computed nor passed on
//   1 kSpecFlat       flat-shaded colour copies are passed on
//   2 kSpecLights     lights engine_ffp_vs evaluates (a compile-time loop)
// ---------------------------------------------------------------------------
constant uint kSpecTexcoords [[function_constant(0)]];
constant bool kSpecFlat [[function_constant(1)]];
constant uint kSpecLights [[function_constant(2)]];
constant bool kAllTexcoords = !is_function_constant_defined(kSpecTexcoords);
constant bool kHasTc0 = kAllTexcoords || kSpecTexcoords > 0;
constant bool kHasTc1 = kAllTexcoords || kSpecTexcoords > 1;
constant bool kHasTc2 = kAllTexcoords || kSpecTexcoords > 2;
constant bool kHasTc3 = kAllTexcoords || kSpecTexcoords > 3;
constant bool kHasTc4 = kAllTexcoords || kSpecTexcoords > 4;
constant bool kHasTc5 = kAllTexcoords || kSpecTexcoords > 5;
constant bool kHasTc6 = kAllTexcoords || kSpecTexcoords > 6;
constant bool kHasTc7 = kAllTexcoords || kSpecTexcoords > 7;
constant bool kHasFlat = !is_function_constant_defined(kSpecFlat) || kSpecFlat;
// 32 kSpecClipPlanes: user clip planes the vertex stage writes as clip distances (0-6; undefined: none).
constant uint kSpecClipPlanes [[function_constant(32)]];
constant uint kClipPlanes = is_function_constant_defined(kSpecClipPlanes) ? kSpecClipPlanes : 0u;
constant bool kHasClip = kClipPlanes > 0u;
// 33 kSpecBorder: stages whose 2D texture uses D3DTADDRESS_BORDER, one bit per stage (fragment stages). Only
// they compile the border-colour sample; undefined: every stage checks its extra word at run time.
constant uint kSpecBorder [[function_constant(33)]];
constant bool kBorderFixed = is_function_constant_defined(kSpecBorder);
// 35 kSpecWDepth: D3DZB_USEW. The vertex stage passes clip w on (perspective-correct, so exact: w is affine in eye
// space); the fragment stage writes (w - w-near) / (w-far - w-near) into the viewport's depth range. Undefined: off.
// 36 kSpecLinePattern: D3DRS_LINEPATTERN on a line draw. The vertex stage passes its window position on, flat, so
// each segment counts from its first vertex; the fragment stage drops the pixels whose pattern bit is 0.
constant bool kSpecWDepth [[function_constant(35)]];
constant bool kHasWDepth = is_function_constant_defined(kSpecWDepth) && kSpecWDepth;
constant bool kSpecLinePattern [[function_constant(36)]];
constant bool kHasLinePattern = is_function_constant_defined(kSpecLinePattern) && kSpecLinePattern;
// 37 kSpecLineExtend: D3DRS_LASTPIXEL on a line draw (D3D8_HISTORY.html 2026-11-04 "LASTPIXEL: done, single-pass"). The
// draw is a line list of
// 2 x segments vertices; vertex k reads its source vertex through LineDraw (buffer 22) and the index buffer (23),
// and a segment end that draws its last pixel also evaluates its start and moves along their clip-space line by one
// pixel (extend_line). Vertex stages only; undefined: off.
// 38 kSpecDither: D3DRS_DITHERENABLE on a 16-bit colour target (D3D8_HISTORY.html 2026-11-04
// "Closing the audited gaps, step 8: DITHERENABLE"): 1 R5G6B5 (5-6-5),
// 2 X1R5G5B5 / A1R5G5B5 (5-5-5); undefined or 0: none. 39 kSpecShaderBlend: such a draw with blending blends in the
// fragment function, reading the target (the dither follows the blend, as the era's hardware did); the pipeline's own
// blending is then off. The word: bit 0 on, then mtlhal's src / dst factors and operation for rgb, then for alpha.
constant uint kSpecDither [[function_constant(38)]];
constant uint kDitherLayout = is_function_constant_defined(kSpecDither) ? kSpecDither : 0u;
constant bool kDither = kDitherLayout != 0u;
constant uint kSpecShaderBlend [[function_constant(39)]];
constant uint kShaderBlendWord = is_function_constant_defined(kSpecShaderBlend) ? kSpecShaderBlend : 0u;
constant bool kShaderBlend = (kShaderBlendWord & 1u) != 0u;
constant bool kSpecLineExtend [[function_constant(37)]];
constant bool kLineExtend = is_function_constant_defined(kSpecLineExtend) && kSpecLineExtend;
// 6 kSpecWrap: D3DRS_WRAPn bits (u v w q) of each stage's coordinates, 4 bits per stage. A wrapped stage also
// gets its coordinates shifted by half (wtc*), and the fragment stage interpolates the short way round
// (wrap_select). Undefined: no wrapping.
// 7 kSpecPointSprite: POINTSPRITEENABLE on a point draw: every stage's coordinates are the point coordinate,
// (0, 0) top-left to (1, 1) bottom-right (fragment stage only).
constant bool kSpecPointSprite [[function_constant(7)]];
constant bool kPointSprite = is_function_constant_defined(kSpecPointSprite) && kSpecPointSprite;
constant uint kSpecWrap [[function_constant(6)]];
constant uint kWrapBits = is_function_constant_defined(kSpecWrap) ? kSpecWrap : 0u;
#define D3D8_WRAP_CONSTANTS(i)                                                                       \
  constant uint kWrap##i = (kWrapBits >> (4 * i)) & 0xFu;                                           \
  constant bool kHasWrap##i = kHasTc##i && kWrap##i != 0u;
D3D8_WRAP_CONSTANTS(0)
D3D8_WRAP_CONSTANTS(1)
D3D8_WRAP_CONSTANTS(2)
D3D8_WRAP_CONSTANTS(3)
D3D8_WRAP_CONSTANTS(4)
D3D8_WRAP_CONSTANTS(5)
D3D8_WRAP_CONSTANTS(6)
D3D8_WRAP_CONSTANTS(7)
constant bool kFixedLights = is_function_constant_defined(kSpecLights);

// Fragment-stage specialization (engine ffp_packer.h ShaderKey, D3D8_FINDINGS.html 2026-10-29 "The stage logic is the
// dominant cost of engine_ffp_fs"):
//   3 kSpecActive     stages that run
//   4 kSpecAlphaFunc  alpha test (Metal compare + 1, 0 = off)
//   5 kSpecFsFlags    fog / table fog / specular add / flat shading
//   8-15, 16-23, 24-31  each stage's colour, alpha and extra words (uniform
//                     ops.x / .y / .z; extra bit 24: the stage has a LOD bias)
// Defined, they replace the uniform values so the stage cascade, sampling and
// alpha test / fog compile to just the state in use; undefined, the shader is
// the general one.
constant uint kSpecActive [[function_constant(3)]];
constant uint kSpecAlphaFunc [[function_constant(4)]];
constant uint kSpecFsFlags [[function_constant(5)]];
constant bool kStagesFixed = is_function_constant_defined(kSpecActive);
constant bool kFinishFixed = is_function_constant_defined(kSpecFsFlags);
constant uint kAlphaFunc = is_function_constant_defined(kSpecAlphaFunc) ? kSpecAlphaFunc : 0u;
constant uint kFsFlagsFixed = is_function_constant_defined(kSpecFsFlags) ? kSpecFsFlags : 0u;
constant uint kStageHasLodBias = 1u << 24;
#define D3D8_STAGE_CONSTANTS(i)                                                                     \
  constant uint kSpecColor##i [[function_constant(8 + i)]];                                         \
  constant uint kSpecAlpha##i [[function_constant(16 + i)]];                                        \
  constant uint kSpecExtra##i [[function_constant(24 + i)]];                                        \
  constant uint kColor##i = is_function_constant_defined(kSpecColor##i) ? kSpecColor##i : 0u;       \
  constant uint kAlpha##i = is_function_constant_defined(kSpecAlpha##i) ? kSpecAlpha##i : 0u;       \
  constant uint kExtra##i = is_function_constant_defined(kSpecExtra##i) ? kSpecExtra##i : 0u;
D3D8_STAGE_CONSTANTS(0)
D3D8_STAGE_CONSTANTS(1)
D3D8_STAGE_CONSTANTS(2)
D3D8_STAGE_CONSTANTS(3)
D3D8_STAGE_CONSTANTS(4)
D3D8_STAGE_CONSTANTS(5)
D3D8_STAGE_CONSTANTS(6)
D3D8_STAGE_CONSTANTS(7)

// The varyings, shared by the vertex output and the fragment input (Metal links them by member name).
// diffuse_flat / specular_flat: D3DSHADE_FLAT, the provoking vertex's colours; wtc*: fract(tc + 0.5) for
// D3DRS_WRAPn (wrap_select); fog: vertex fog factor (1 = no fog); fog_depth: eye depth for table fog.
#define FFP_VARYINGS \
  float4 position [[position]]; \
  float point_size [[point_size]]; \
  float4 diffuse; \
  float4 specular; \
  float4 diffuse_flat [[flat, function_constant(kHasFlat)]]; \
  float4 specular_flat [[flat, function_constant(kHasFlat)]]; \
  float4 tc0 [[function_constant(kHasTc0)]]; \
  float4 tc1 [[function_constant(kHasTc1)]]; \
  float4 tc2 [[function_constant(kHasTc2)]]; \
  float4 tc3 [[function_constant(kHasTc3)]]; \
  float4 tc4 [[function_constant(kHasTc4)]]; \
  float4 tc5 [[function_constant(kHasTc5)]]; \
  float4 tc6 [[function_constant(kHasTc6)]]; \
  float4 tc7 [[function_constant(kHasTc7)]]; \
  float4 wtc0 [[function_constant(kHasWrap0)]]; \
  float4 wtc1 [[function_constant(kHasWrap1)]]; \
  float4 wtc2 [[function_constant(kHasWrap2)]]; \
  float4 wtc3 [[function_constant(kHasWrap3)]]; \
  float4 wtc4 [[function_constant(kHasWrap4)]]; \
  float4 wtc5 [[function_constant(kHasWrap5)]]; \
  float4 wtc6 [[function_constant(kHasWrap6)]]; \
  float4 wtc7 [[function_constant(kHasWrap7)]]; \
  float fog; \
  float fog_depth; \
  float wdepth [[function_constant(kHasWDepth)]]; \
  float2 line_start [[flat, function_constant(kHasLinePattern)]];

// Fragment stage input.
struct FfpVaryings {
  FFP_VARYINGS
};

// Fragment stage output: the colour, and with the W-buffer the depth.
struct FfpFragmentOut {
  float4 color [[color(0)]];
  float depth [[depth(any), function_constant(kHasWDepth)]];
};

// Vertex stage output: the varyings plus the user clip distances (a fragment input may not hold them).
struct FfpVertexOut {
  FFP_VARYINGS
  float clip_distance [[clip_distance, function_constant(kHasClip)]] [6];   // user clip planes
};

// The W-buffer and line pattern varyings from the final clip position (both vertex stages). The line start is in D3D
// window coordinates (the viewport transform without the pixel-centre offset).
template <typename Out>
static void depth_line_outputs(thread Out& out, constant FfpVertexUniforms& u) {
  if (kHasWDepth) out.wdepth = out.position.w;
  if (kHasLinePattern) {
    float4 p = out.position;
    float2 ndc = p.w != 0.0 ? p.xy / p.w : float2(0.0);
    out.line_start = float2(u.viewport.x + (ndc.x + 1.0) * 0.5 * u.viewport.z,
                            u.viewport.y + (1.0 - ndc.y) * 0.5 * u.viewport.w);
  }
}

// A line draw's vertex k (constant 37): its source vertex. ld: x first index (indexed) or first
// vertex, y base vertex (int bits), z kLine* flags, w line vertices (2 x segments). Strips are drawn as lists: segment
// k / 2 runs from strip vertex k / 2 to k / 2 + 1.
constant uint kLineIndexed = 1u, kLineIndex32 = 2u, kLineStrip = 4u;
// The draw position of line vertex k (strips: segment k / 2 runs from position k / 2 to k / 2 + 1), and the source
// vertex at a draw position.
static uint line_position(constant uint4& ld, uint k) {
  return (ld.z & kLineStrip) != 0u ? (k >> 1) + (k & 1u) : k;
}
static uint line_vertex_at(constant uint4& ld, device const uchar* indices, uint pos) {
  if ((ld.z & kLineIndexed) == 0u) return ld.x + pos;
  uint i = ld.x + pos;
  uint index = (ld.z & kLineIndex32) != 0u ? reinterpret_cast<device const uint*>(indices)[i]
                                           : uint(reinterpret_cast<device const ushort*>(indices)[i]);
  return uint(int(index) + as_type<int>(ld.y));
}
static uint line_source(constant uint4& ld, device const uchar* indices, uint k) {
  return line_vertex_at(ld, indices, line_position(ld, k));
}
// Whether vertex k ends a segment that draws its last pixel: every list segment, a strip's final one only (Microsoft,
// Rasterization Rules: a strip's other segments never draw their last pixel).
static bool line_end_extends(constant uint4& ld, uint k) {
  return (k & 1u) != 0u && ((ld.z & kLineStrip) == 0u || k + 1u == ld.w);
}
// The parameter t > 1 on the clip-space line from s (segment start) through e (end) whose window position is one pixel
// past e's along the major axis: ndc(t) = (s + t (e - s)).xy / w(t) = n solved for t. 1 (no change) for a zero-length
// segment or an end behind the eye (clipping decides those).
static float line_extend_t(float4 s, float4 e, constant FfpVertexUniforms& u) {
  if (s.w <= 0.0 || e.w <= 0.0) return 1.0;
  float2 per_pixel = 2.0 / max(u.viewport.zw, float2(1.0));   // ndc units per pixel
  float2 d = (e.xy / e.w - s.xy / s.w) / per_pixel;
  bool x_major = abs(d.x) >= abs(d.y);
  float major = x_major ? d.x : d.y;
  if (major == 0.0) return 1.0;
  float n = (x_major ? e.x / e.w : e.y / e.w) + (major > 0.0 ? 1.0 : -1.0) * (x_major ? per_pixel.x : per_pixel.y);
  float sc = x_major ? s.x : s.y, ec = x_major ? e.x : e.y;
  float denom = (ec - sc) - n * (e.w - s.w);
  if (denom == 0.0) return 1.0;
  float t = (n * s.w - sc) / denom;
  return isfinite(t) && t > 1.0 ? t : 1.0;
}
// e moved to t on the line from s: every interpolated output by the same t, so the segment's pixels keep their values
// (perspective-correct interpolation of the longer segment is the same function of the clip-space parameter). The flat
// outputs are the start vertex's in the rasterizer (the provoking vertex), so e's stay.
static FfpVertexOut extend_line(thread const FfpVertexOut& s, thread const FfpVertexOut& e, constant FfpVertexUniforms& u) {
  float t = line_extend_t(s.position, e.position, u);
  FfpVertexOut out = e;
  out.position = mix(s.position, e.position, t);
  out.diffuse = mix(s.diffuse, e.diffuse, t);
  out.specular = mix(s.specular, e.specular, t);
  if (kHasTc0) out.tc0 = mix(s.tc0, e.tc0, t);
  if (kHasTc1) out.tc1 = mix(s.tc1, e.tc1, t);
  if (kHasTc2) out.tc2 = mix(s.tc2, e.tc2, t);
  if (kHasTc3) out.tc3 = mix(s.tc3, e.tc3, t);
  if (kHasTc4) out.tc4 = mix(s.tc4, e.tc4, t);
  if (kHasTc5) out.tc5 = mix(s.tc5, e.tc5, t);
  if (kHasTc6) out.tc6 = mix(s.tc6, e.tc6, t);
  if (kHasTc7) out.tc7 = mix(s.tc7, e.tc7, t);
  if (kHasWrap0) out.wtc0 = mix(s.wtc0, e.wtc0, t);
  if (kHasWrap1) out.wtc1 = mix(s.wtc1, e.wtc1, t);
  if (kHasWrap2) out.wtc2 = mix(s.wtc2, e.wtc2, t);
  if (kHasWrap3) out.wtc3 = mix(s.wtc3, e.wtc3, t);
  if (kHasWrap4) out.wtc4 = mix(s.wtc4, e.wtc4, t);
  if (kHasWrap5) out.wtc5 = mix(s.wtc5, e.wtc5, t);
  if (kHasWrap6) out.wtc6 = mix(s.wtc6, e.wtc6, t);
  if (kHasWrap7) out.wtc7 = mix(s.wtc7, e.wtc7, t);
  out.fog = mix(s.fog, e.fog, t);
  out.fog_depth = mix(s.fog_depth, e.fog_depth, t);
  if (kHasWDepth) out.wdepth = mix(s.wdepth, e.wdepth, t);
  if (kHasClip)
    for (uint i = 0; i < 6; ++i) out.clip_distance[i] = mix(s.clip_distance[i], e.clip_distance[i], t);
  return out;
}

// Point size (D3D8 point sprite rules): `si` from PSIZE / oPts or D3DRS_POINTSIZE; with POINTSCALEENABLE on a
// transformed fixed-function vertex, viewport height * si * sqrt(1 / (A + B * De + C * De^2)) for the eye
// distance De; then clamped to [POINTSIZE_MIN, POINTSIZE_MAX] (and at least one pixel, the smallest Metal draws).
static float point_size_final(constant FfpVertexUniforms& u, float si, bool scale, float eye_distance) {
  float s = si;
  if (scale) {
    float d = u.point.x + u.point.y * eye_distance + u.point.z * eye_distance * eye_distance;
    s = u.viewport.w * si * (d > 0.0 ? rsqrt(d) : 0.0);
  }
  return max(clamp(s, u.point.w, u.misc.w), 1.0);
}

// D3DRS_WRAPn, vertex side: the coordinates again with the seam moved to 0.5.
// User clip planes: dot(plane, p) < 0 is clipped (D3D: visible where Ax + By + Cz + Dw >= 0). Unused
// distances stay positive.
static void write_clip_distances(thread FfpVertexOut& out, constant FfpVertexUniforms& u, float4 p) {
  if (!kHasClip) return;
  for (uint i = 0; i < 6; ++i) out.clip_distance[i] = i < kClipPlanes ? dot(u.clip_planes[i], p) : 1.0;
}

// The clip-status pass (D3D8_HISTORY.html 2026-11-04 "Finishing D3D8 parity, step 6: Set/GetClipStatus and GetInfo";
// the *_clip vertex entries, which return void: Metal runs a pipeline without rasterization only for those): the
// vertex's D3DCS code (engine/clip_code.h, Microsoft's clip volume: -w <= x <= w, -w <= y <= w with +y up, 0 <= z <= w)
// from its clip-space position before ZBIAS, plus each packed user plane the vertex is behind (`plane_point` in the
// planes' space; `plane_bits[i]`: packed plane i's D3DCS bit), into the buffer: [0] ORs (ClipUnion), [1] ANDs
// (ClipIntersection); and the 2-D extents (D3D7_RUNBOOK.html §5.6): the vertex's screen position through the viewport
// into `ext` (min x, max x, min y, max y as engine/clip_code.h's OrderedKey; a vertex at or behind the eye, w <= 0,
// has none). `plane_bits[6]`: which of the two the pass records (kClipRecordCodes 1, kClipRecordExtents 2).
static uint ordered_key(float f) {
  uint b = as_type<uint>(f);
  return (b & 0x80000000u) != 0u ? ~b : (b | 0x80000000u);
}

static void record_clip_status(device atomic_uint* cs, device atomic_uint* ext, constant uint* plane_bits,
                               constant FfpVertexUniforms& u, float4 clip, float4 plane_point, bool planes) {
  uint record = plane_bits[6];
  if ((record & 2u) != 0u && clip.w > 0.0) {
    float2 ndc = clip.xy / clip.w;
    uint kx = ordered_key(u.viewport.x + (ndc.x + 1.0) * 0.5 * u.viewport.z);
    uint ky = ordered_key(u.viewport.y + (1.0 - ndc.y) * 0.5 * u.viewport.w);
    atomic_fetch_min_explicit(&ext[0], kx, memory_order_relaxed);
    atomic_fetch_max_explicit(&ext[1], kx, memory_order_relaxed);
    atomic_fetch_min_explicit(&ext[2], ky, memory_order_relaxed);
    atomic_fetch_max_explicit(&ext[3], ky, memory_order_relaxed);
  }
  if ((record & 1u) == 0u) return;
  uint code = 0u;
  if (clip.x < -clip.w) code |= 0x01u;   // LEFT
  if (clip.x > clip.w) code |= 0x02u;    // RIGHT
  if (clip.y > clip.w) code |= 0x04u;    // TOP
  if (clip.y < -clip.w) code |= 0x08u;   // BOTTOM
  if (clip.z < 0.0) code |= 0x10u;       // FRONT
  if (clip.z > clip.w) code |= 0x20u;    // BACK
  if (planes)
    for (uint i = 0; i < kClipPlanes; ++i)
      if (dot(u.clip_planes[i], plane_point) < 0.0) code |= plane_bits[i];
  atomic_fetch_or_explicit(&cs[0], code, memory_order_relaxed);
  atomic_fetch_and_explicit(&cs[1], code, memory_order_relaxed);
}

static void wrap_outputs(thread FfpVertexOut& out) {
  if (kHasWrap0) out.wtc0 = fract(out.tc0 + 0.5);
  if (kHasWrap1) out.wtc1 = fract(out.tc1 + 0.5);
  if (kHasWrap2) out.wtc2 = fract(out.tc2 + 0.5);
  if (kHasWrap3) out.wtc3 = fract(out.tc3 + 0.5);
  if (kHasWrap4) out.wtc4 = fract(out.tc4 + 0.5);
  if (kHasWrap5) out.wtc5 = fract(out.tc5 + 0.5);
  if (kHasWrap6) out.wtc6 = fract(out.tc6 + 0.5);
  if (kHasWrap7) out.wtc7 = fract(out.tc7 + 0.5);
}

// D3DRS_WRAPn, fragment side. D3D interpolates a wrapped coordinate the short way round the [0, 1) cylinder
// (0.9 -> 0.1 passes 1.0). Of the plain and the half-shifted interpolation, the one that changes less across
// the triangle took the short way (its screen-space rate is smaller), so it is used, shifted back
// (equal modulo 1, which is what a wrapped coordinate means).
static float4 wrap_select(float4 tc, float4 wtc, uint bits) {
  float4 a = fwidth(tc), b = fwidth(wtc);
  for (uint c = 0; c < 4; ++c) {
    // One choice per 2x2 quad: mixing the two inside a quad makes neighbours differ by 1, and the sampler's
    // mip level from that jump is the smallest one (speckles on wrapped meshes, misc_states vs Windows).
    bool shifted = quad_any(((bits >> c) & 1u) != 0u && b[c] < a[c]);
    if (shifted) tc[c] = wtc[c] - 0.5;
  }
  return tc;
}

static float fog_factor(uint mode, float d, float start, float end, float density) {
  if (mode == 3) return (end - d) / (end - start);           // linear
  if (mode == 1) return exp(-d * density);                   // exp
  if (mode == 2) { float x = d * density; return exp(-x * x); }   // exp2
  return 1.0;
}

static float4 material_color(uint source, float4 material, float4 vdiffuse, float4 vspecular,
                             bool has_diffuse, bool has_specular) {
  if (source == 1 && has_diffuse) return vdiffuse;
  if (source == 2 && has_specular) return vspecular;
  return material;
}

static float4 texcoord_for_stage(constant FfpVertexUniforms& u, thread const Streams& st, uint vid, uint stage,
                                 float3 pos_view, float3 normal_view) {
  uint4 tcfg = u.texcoord[stage];
  uint index = tcfg.x;
  uint set = index & 0xFFFFu;
  uint gen = index & 0xFFFF0000u;
  float4 tc;
  if (gen == 0x10000u) {                 // D3DTSS_TCI_CAMERASPACENORMAL
    tc = float4(normal_view, 1.0);
  } else if (gen == 0x20000u) {          // D3DTSS_TCI_CAMERASPACEPOSITION
    tc = float4(pos_view, 1.0);
  } else if (gen == 0x30000u) {          // D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR
    float3 eye = (u.flags.x & kVsLocalViewer) ? normalize(pos_view) : float3(0.0, 0.0, 1.0);
    tc = float4(reflect(eye, normal_view), 1.0);
  } else {
    // Missing components default to (0, 0, 0, 1).
    tc = fetch(u, st, kRegTexCoord0 + (set & 7u), vid, float4(0.0, 0.0, 0.0, 1.0));
    if ((tcfg.y & 0xFFu) != 0) {
      // For the texture matrix, an n-component coordinate is followed by a 1
      // (2D: (u, v, 1, 0), so the translation sits in the third row).
      uint n = tcfg.z;
      if (n == 1) tc = float4(tc.x, 1.0, 0.0, 0.0);
      else if (n == 2) tc = float4(tc.xy, 1.0, 0.0);
      else if (n == 3) tc = float4(tc.xyz, 1.0);
    }
  }
  uint ttff = tcfg.y & 0xFFu;            // D3DTTFF_COUNTn, 0 = disabled
  if (ttff != 0) tc = u.texture[stage] * tc;
  return tc;
}

// The fixed-function vertex stage; `record_clip`: the clip-status entry (records the vertex's clip code).
static FfpVertexOut ffp_vertex(uint vid, thread const Streams& st, constant FfpVertexUniforms& u,
                               device const FfpBlendMatrix* palette, device atomic_uint* clip_status,
                               device atomic_uint* clip_extents, constant uint* clip_plane_bits, bool record_clip) {
  FfpVertexOut out;
  uint flags = u.flags.x;
  bool pretransformed = (flags & kVsPretransformed) != 0;

  float4 pos = fetch(u, st, kRegPosition, vid, float4(0.0, 0.0, 0.0, 1.0));
  bool has_diffuse = has_reg(u, kRegDiffuse);
  bool has_specular = has_reg(u, kRegSpecular);
  float4 vdiffuse = fetch(u, st, kRegDiffuse, vid, float4(1.0));
  float4 vspecular = fetch(u, st, kRegSpecular, vid, float4(0.0, 0.0, 0.0, 1.0));

  float3 pos_view = float3(0.0);
  float3 normal_view = float3(0.0, 0.0, 1.0);

  if (pretransformed) {
    // Screen-space x, y, z and 1/w: undo the D3D viewport transform. The
    // half-pixel offset is applied by the viewport the frontend sets.
    float w = (pos.w != 0.0 && isfinite(pos.w)) ? 1.0 / pos.w : 1.0;
    float2 ndc = float2((pos.x - u.viewport.x) / u.viewport.z * 2.0 - 1.0,
                        1.0 - (pos.y - u.viewport.y) / u.viewport.w * 2.0);
    float zr = u.depth_range.y - u.depth_range.x;
    float z = zr != 0.0 ? (pos.z - u.depth_range.x) / zr : pos.z;
    out.position = float4(ndc * w, (z + u.misc.y) * w, w);
    // Pre-transformed: back in clip space (before ZBIAS); no user planes (no world position; none clip them).
    if (record_clip) record_clip_status(clip_status, clip_extents, clip_plane_bits, u, float4(ndc * w, z * w, w), float4(0.0), false);
    out.diffuse = vdiffuse;
    out.specular = vspecular;
    out.fog = vspecular.a;
    out.fog_depth = pos.z;
  } else {
    float3 n = fetch(u, st, kRegNormal, vid, float4(0.0)).xyz;
    if ((u.flags.z & kVsTween) != 0) {
      // Tweening: position = position1 * (1 - t) + position2 * t, the same for the normal; each only when its
      // second register is declared (Microsoft's "Vertex Tweening").
      float t = u.tween.x;
      if (has_reg(u, kRegPosition2)) pos.xyz = mix(pos.xyz, fetch(u, st, kRegPosition2, vid, float4(0.0)).xyz, t);
      if (has_reg(u, kRegNormal2)) n = mix(n, fetch(u, st, kRegNormal2, vid, float4(0.0)).xyz, t);
    }
    float4 pv;
    uint blend = u.flags.z;
    if ((blend & kVsBlendOn) != 0) {
      // Vertex blending: weights w0..w(n-1) from the vertex, the last 1 - their sum; each matrix
      // (0..n, or the vertex's UBYTE4 indices) transforms position and normal, the results are
      // blended in view space. Missing weights read as 0.
      uint nw = blend & 0xFFu;
      float4 bw = fetch(u, st, kRegBlendWeight, vid, float4(0.0));
      float4 bi = float4(0.0, 1.0, 2.0, 3.0);
      if ((blend & kVsBlendIndexed) != 0) {
        bi = fetch(u, st, kRegBlendIndices, vid, float4(0.0));
        if (u.element[kRegBlendIndices].w == 4u) bi = bi.zyxw * 255.0;   // D3DCOLOR: undo fetch's swizzle and scale
      }
      pv = float4(0.0);
      float3 nv = float3(0.0);
      float last = 1.0;
      for (uint i = 0; i <= nw; ++i) {
        float w = i < nw ? bw[i] : last;
        last -= w;
        // Past the matrices set so far: the entry after them, an identity world matrix.
        device const FfpBlendMatrix& m = palette[min(uint(bi[i] + 0.5), blend >> 16)];
        pv += w * (m.world_view * float4(pos.xyz, 1.0));
        nv += w * (m.normal_matrix * float4(n, 0.0)).xyz;
      }
      normal_view = nv;
    } else {
      pv = u.world_view * float4(pos.xyz, 1.0);
      normal_view = (u.normal_matrix * float4(n, 0.0)).xyz;
    }
    pos_view = pv.xyz;
    write_clip_distances(out, u, float4(pv.xyz, 1.0));   // world-space planes, moved to view space
    float4 clip = u.projection * pv;
    // The planes as write_clip_distances judges them (world-space planes, moved to view space, against pv).
    if (record_clip) record_clip_status(clip_status, clip_extents, clip_plane_bits, u, clip, float4(pv.xyz, 1.0), true);
    clip.z += u.misc.y * clip.w;   // D3DRS_ZBIAS as an absolute depth offset
    out.position = clip;
    if ((flags & kVsNormalize) != 0 && dot(normal_view, normal_view) > 0.0) normal_view = normalize(normal_view);

    if ((flags & kVsLighting) != 0) {
      uint src = u.flags.w;
      bool cv = (flags & kVsColorVertex) != 0;
      float4 md = material_color(cv ? (src & 3u) : 0u, u.material_diffuse, vdiffuse, vspecular, has_diffuse, has_specular);
      float4 ms = material_color(cv ? ((src >> 2) & 3u) : 0u, u.material_specular, vdiffuse, vspecular, has_diffuse, has_specular);
      float4 ma = material_color(cv ? ((src >> 4) & 3u) : 0u, u.material_ambient, vdiffuse, vspecular, has_diffuse, has_specular);
      float4 me = material_color(cv ? ((src >> 6) & 3u) : 0u, u.material_emissive, vdiffuse, vspecular, has_diffuse, has_specular);

      float3 ambient = u.global_ambient.rgb;
      float3 diffuse = float3(0.0);
      float3 specular = float3(0.0);
      float3 to_eye = (flags & kVsLocalViewer) != 0 ? -normalize(pos_view) : float3(0.0, 0.0, -1.0);
      bool do_specular = (flags & kVsSpecular) != 0;
      uint count = kFixedLights ? kSpecLights : u.flags.y;
      for (uint i = 0; i < 8; ++i) {
        if (i >= count) break;
        FfpLightUniform l = u.lights[i];
        uint type = uint(l.position.w);
        float3 L;
        float atten = 1.0;
        if (type == 3u) {
          L = -l.direction.xyz;
        } else {
          float3 d = l.position.xyz - pos_view;
          float dist = length(d);
          if (dist > l.direction.w) continue;   // outside range
          L = dist > 0.0 ? d / dist : float3(0.0, 0.0, 1.0);
          float a = l.attenuation.x + l.attenuation.y * dist + l.attenuation.z * dist * dist;
          atten = a > 0.0 ? 1.0 / a : 1.0;
          if (type == 2u) {
            float rho = dot(-L, l.direction.xyz);
            float cos_theta = l.spot.x, cos_phi = l.spot.y;
            if (rho <= cos_phi) atten = 0.0;
            else if (rho < cos_theta)
              atten *= pow(saturate((rho - cos_phi) / max(cos_theta - cos_phi, 1e-6)), l.attenuation.w);
          }
        }
        float ndl = dot(normal_view, L);
        ambient += atten * l.ambient.rgb;
        if (ndl > 0.0) {
          diffuse += atten * ndl * l.diffuse.rgb;
          if (do_specular) {
            float3 h = normalize(L + to_eye);
            float ndh = max(dot(normal_view, h), 0.0);
            specular += atten * pow(ndh, u.misc.x) * l.specular.rgb;
          }
        }
      }
      out.diffuse = float4(saturate(me.rgb + ma.rgb * ambient + md.rgb * diffuse), saturate(md.a));
      out.specular = float4(saturate(ms.rgb * specular), saturate(ms.a));
    } else {
      out.diffuse = vdiffuse;
      out.specular = vspecular;
    }

    float depth = (flags & kVsRangeFog) != 0 ? length(pos_view) : abs(pos_view.z);
    uint vmode = uint(u.fog.w);
    out.fog = vmode != 0 ? saturate(fog_factor(vmode, depth, u.fog.x, u.fog.y, u.fog.z)) : out.specular.a;
    out.fog_depth = abs(pos_view.z);
  }

  {
    float si = has_reg(u, kRegPointSize) ? fetch(u, st, kRegPointSize, vid, float4(1.0)).x : u.misc.z;
    bool scale = (flags & kVsPointScale) != 0 && !pretransformed;
    out.point_size = point_size_final(u, si, scale, length(pos_view));
  }
  if (kHasTc0) out.tc0 = texcoord_for_stage(u, st, vid, 0, pos_view, normal_view);
  if (kHasTc1) out.tc1 = texcoord_for_stage(u, st, vid, 1, pos_view, normal_view);
  if (kHasTc2) out.tc2 = texcoord_for_stage(u, st, vid, 2, pos_view, normal_view);
  if (kHasTc3) out.tc3 = texcoord_for_stage(u, st, vid, 3, pos_view, normal_view);
  if (kHasTc4) out.tc4 = texcoord_for_stage(u, st, vid, 4, pos_view, normal_view);
  if (kHasTc5) out.tc5 = texcoord_for_stage(u, st, vid, 5, pos_view, normal_view);
  if (kHasTc6) out.tc6 = texcoord_for_stage(u, st, vid, 6, pos_view, normal_view);
  if (kHasTc7) out.tc7 = texcoord_for_stage(u, st, vid, 7, pos_view, normal_view);
  wrap_outputs(out);
  if (kHasFlat) {
    out.diffuse_flat = out.diffuse;
    out.specular_flat = out.specular;
  }
  depth_line_outputs(out, u);
  return out;
}

// Vertex streams 0-7 as entry arguments, and the Streams they make.
#define ENGINE_STREAM_ARGS                                                                         \
  device const uchar* s0 [[buffer(0)]], device const uchar* s1 [[buffer(1)]],                    \
  device const uchar* s2 [[buffer(2)]], device const uchar* s3 [[buffer(3)]],                    \
  device const uchar* s4 [[buffer(4)]], device const uchar* s5 [[buffer(5)]],                    \
  device const uchar* s6 [[buffer(6)]], device const uchar* s7 [[buffer(7)]]
#define ENGINE_STREAMS                                                                             \
  Streams st;                                                                                      \
  st.s0 = s0; st.s1 = s1; st.s2 = s2; st.s3 = s3; st.s4 = s4; st.s5 = s5; st.s6 = s6; st.s7 = s7

// The line-draw arguments (constant 37): LineDraw and the index buffer.
#define ENGINE_LINE_ARGS                                                                           \
  constant uint4& line_draw [[buffer(22), function_constant(kLineExtend)]],                       \
  device const uchar* line_indices [[buffer(23), function_constant(kLineExtend)]]

vertex FfpVertexOut engine_ffp_vs(uint vid [[vertex_id]], ENGINE_STREAM_ARGS,
                                  constant FfpVertexUniforms& u [[buffer(16)]],
                                  device const FfpBlendMatrix* palette [[buffer(19)]], ENGINE_LINE_ARGS) {
  ENGINE_STREAMS;
  if (kLineExtend) {
    FfpVertexOut e = ffp_vertex(line_source(line_draw, line_indices, vid), st, u, palette, nullptr, nullptr, nullptr, false);
    if (!line_end_extends(line_draw, vid)) return e;
    FfpVertexOut s = ffp_vertex(line_source(line_draw, line_indices, vid - 1u), st, u, palette, nullptr, nullptr,
                                nullptr, false);
    return extend_line(s, e, u);
  }
  return ffp_vertex(vid, st, u, palette, nullptr, nullptr, nullptr, false);
}

// The clip-status pass's entry (no rasterization: void).
vertex void engine_ffp_clip_vs(uint vid [[vertex_id]], ENGINE_STREAM_ARGS,
                               constant FfpVertexUniforms& u [[buffer(16)]],
                               device const FfpBlendMatrix* palette [[buffer(19)]],
                               device atomic_uint* clip_status [[buffer(20)]],
                               constant uint* clip_plane_bits [[buffer(21)]],
                               device atomic_uint* clip_extents [[buffer(24)]]) {
  ENGINE_STREAMS;
  ffp_vertex(vid, st, u, palette, clip_status, clip_extents, clip_plane_bits, true);
}

// ---------------------------------------------------------------------------
// Fragment stage
// ---------------------------------------------------------------------------
// Resolves a D3DTA_* argument (select | COMPLEMENT 0x10 | ALPHAREPLICATE 0x20).
static float4 stage_arg(uint arg, float4 current, float4 diffuse, float4 specular, float4 texel, float4 tfactor,
                        float4 temp) {
  float4 v;
  switch (arg & 0xFu) {
    case 0: v = diffuse; break;      // D3DTA_DIFFUSE
    case 1: v = current; break;      // D3DTA_CURRENT
    case 2: v = texel; break;        // D3DTA_TEXTURE
    case 3: v = tfactor; break;      // D3DTA_TFACTOR
    case 4: v = specular; break;     // D3DTA_SPECULAR
    case 5: v = temp; break;         // D3DTA_TEMP
    default: v = current; break;
  }
  if ((arg & 0x10u) != 0) v = 1.0 - v;
  if ((arg & 0x20u) != 0) v = float4(v.a);
  return v;
}

// D3DTEXTUREOP on full vectors; callers take .rgb (colour) or .a (alpha).
static float4 stage_op(uint op, float4 a0, float4 a1, float4 a2, float4 current, float4 diffuse, float4 texel,
                       float4 tfactor) {
  switch (op) {
    case 2: return a1;                                                   // SELECTARG1
    case 3: return a2;                                                   // SELECTARG2
    case 4: return a1 * a2;                                              // MODULATE
    case 5: return saturate(a1 * a2 * 2.0);                              // MODULATE2X
    case 6: return saturate(a1 * a2 * 4.0);                              // MODULATE4X
    case 7: return saturate(a1 + a2);                                    // ADD
    case 8: return saturate(a1 + a2 - 0.5);                              // ADDSIGNED
    case 9: return saturate((a1 + a2 - 0.5) * 2.0);                      // ADDSIGNED2X
    case 10: return saturate(a1 - a2);                                   // SUBTRACT
    case 11: return saturate(a1 + a2 - a1 * a2);                         // ADDSMOOTH
    case 12: return mix(a2, a1, diffuse.a);                              // BLENDDIFFUSEALPHA
    case 13: return mix(a2, a1, texel.a);                                // BLENDTEXTUREALPHA
    case 14: return mix(a2, a1, tfactor.a);                              // BLENDFACTORALPHA
    case 15: return saturate(a1 + a2 * (1.0 - texel.a));                 // BLENDTEXTUREALPHAPM
    case 16: return mix(a2, a1, current.a);                              // BLENDCURRENTALPHA
    case 17: return a1;   // PREMODULATE: arg1; the next stage's CURRENT is multiplied by its texture (D3D8_STAGE)
    case 18: return saturate(float4(a1.rgb + a1.a * a2.rgb, a1.a));      // MODULATEALPHA_ADDCOLOR
    case 19: return saturate(float4(a1.rgb * a2.rgb + a1.a, a1.a));      // MODULATECOLOR_ADDALPHA
    case 20: return saturate(float4((1.0 - a1.a) * a2.rgb + a1.rgb, a1.a));   // MODULATEINVALPHA_ADDCOLOR
    case 21: return saturate(float4((1.0 - a1.rgb) * a2.rgb + a1.a, a1.a));   // MODULATEINVCOLOR_ADDALPHA
    case 22: case 23: return current;                                    // BUMPENVMAP(LUMINANCE): not emulated
    case 24: return float4(saturate(4.0 * dot(a1.rgb - 0.5, a2.rgb - 0.5)));  // DOTPRODUCT3
    case 25: return saturate(a0 + a1 * a2);                              // MULTIPLYADD
    case 26: return mix(a2, a1, a0);                                     // LERP: a0*a1 + (1-a0)*a2
    default: return current;
  }
}

// ox / oy / oz: the stage's colour, alpha and extra words (compile-time when specialized).
static void run_stage(uint ox, uint oy, uint oz, float4 texel, float4 diffuse, float4 specular, float4 tfactor,
                      thread float4& current, thread float4& temp) {
  // Every argument in [0, 1] (D3D8_HISTORY.html 2026-11-04 "The four Windows-behaviour decisions"): a signed format's
  // negative texel reaches the ops as 0, as Windows draws misc_states' V16U16 / X8L8V8U8 discs. The others already are
  // (saturated colours, the factor, CURRENT and TEMP from these ops); bump mapping reads the raw texel outside
  // (prev_texel).
  texel = saturate(texel);
  uint cop = ox & 0xFFu;
  uint aop = oy & 0xFFu;
  float4 c0 = stage_arg((ox >> 24) & 0xFFu, current, diffuse, specular, texel, tfactor, temp);
  float4 c1 = stage_arg((ox >> 8) & 0xFFu, current, diffuse, specular, texel, tfactor, temp);
  float4 c2 = stage_arg((ox >> 16) & 0xFFu, current, diffuse, specular, texel, tfactor, temp);
  float4 color = stage_op(cop, c0, c1, c2, current, diffuse, texel, tfactor);
  float alpha;
  if (cop == 24u) {
    alpha = color.a;                     // DOTPRODUCT3 writes all four channels
  } else if (aop == 1u) {
    alpha = current.a;                   // ALPHAOP DISABLE passes alpha through
  } else {
    float4 a0 = stage_arg((oy >> 24) & 0xFFu, current, diffuse, specular, texel, tfactor, temp);
    float4 a1 = stage_arg((oy >> 8) & 0xFFu, current, diffuse, specular, texel, tfactor, temp);
    float4 a2 = stage_arg((oy >> 16) & 0xFFu, current, diffuse, specular, texel, tfactor, temp);
    alpha = stage_op(aop, a0, a1, a2, current, diffuse, texel, tfactor).a;
  }
  float4 result = float4(color.rgb, alpha);
  if ((oz & 0xFFu) == 5u) temp = result;   // D3DTA_TEMP
  else current = result;
}

// D3DTADDRESS_BORDER (extra word bits 25-26): the sampler clamps to transparent black, so a 2D sample is the
// in-texture texels' weighted sum; `cover` (all ones, the texture's shape, same sampler) gives their total
// weight, and the rest of the footprint is the border colour. Exact for every filter, mip and anisotropy.
// `stage` is a literal at every call, so kSpecBorder removes the branch from the stages without BORDER.
static float4 sample_stage(uint stage, uint ops_z, float lod_bias, texture2d<float> t2d, texturecube<float> tcube,
                           texture3d<float> t3d, texture2d<float> cover, float border_bits, sampler s, float4 tc) {
  uint kind = (ops_z >> 8) & 0xFFu;
  bool projected = ((ops_z >> 16) & 1u) != 0;
  uint count = (ops_z >> 20) & 0xFu;
  if (projected && count >= 2) {
    float q = count == 2 ? tc.y : (count == 3 ? tc.z : tc.w);
    if (q != 0.0) tc = tc / q;
  }
  bool biased = !kStagesFixed || (ops_z & kStageHasLodBias) != 0;
  if (kind == 1u) {
    float4 texel = biased ? t2d.sample(s, tc.xy, bias(lod_bias)) : t2d.sample(s, tc.xy);
    bool may_border = !kBorderFixed || ((kSpecBorder >> stage) & 1u) != 0u;
    if (may_border && ((ops_z >> 25) & 3u) != 0u) {
      float inside = biased ? cover.sample(s, tc.xy, bias(lod_bias)).r : cover.sample(s, tc.xy).r;
      float4 c = unpack_unorm4x8_to_float(as_type<uint>(border_bits));   // D3DCOLOR: (b, g, r, a)
      texel += (1.0 - inside) * float4(c.z, c.y, c.x, c.w);
    }
    return texel;
  }
  if (kind == 2u) return biased ? tcube.sample(s, tc.xyz, bias(lod_bias)) : tcube.sample(s, tc.xyz);
  if (kind == 3u) return biased ? t3d.sample(s, tc.xyz, bias(lod_bias)) : t3d.sample(s, tc.xyz);   // volume: (u, v, w)
  return float4(0.0, 0.0, 0.0, 1.0);    // no texture bound
}

// Bump env mapping: a BUMPENVMAP(LUMINANCE) stage's texel (du, dv[, l])
// perturbs the next stage's coordinates through the bump stage's matrix.
static float4 bump_offset(constant FfpStageUniform& bump_stage, float4 bump_texel, float4 tc) {
  float4 m = bump_stage.bump;
  tc.x += m.x * bump_texel.r + m.z * bump_texel.g;
  tc.y += m.y * bump_texel.r + m.w * bump_texel.g;
  return tc;
}

#define D3D8_STAGE(i, TC)                                                                          \
  if (kHasTc##i && active > i) {                                                                   \
    uint ox = kStagesFixed ? kColor##i : u.stages[i].ops.x;                                        \
    uint oy = kStagesFixed ? kAlpha##i : u.stages[i].ops.y;                                        \
    uint oz = kStagesFixed ? kExtra##i : u.stages[i].ops.z;                                        \
    float4 tc_i = kPointSprite ? float4(point_coord, 0.0, 1.0)                                      \
                               : (kHasWrap##i ? wrap_select(TC, in.wtc##i, kWrap##i) : TC);           \
    uint prev_op = prev_ox & 0xFFu;                                                                \
    bool bumped = prev_op == 22u || prev_op == 23u;                                                \
    if (bumped) tc_i = bump_offset(u.stages[i > 0 ? i - 1 : 0], prev_texel, tc_i);                 \
    float4 texel = sample_stage(i, oz, as_type<float>(u.stages[i].ops.w), t2d[i], tcube[i], t3d[i], tcover[i],  \
                                u.stages[i].bump_l.z, smp[i], tc_i);                             \
    if (prev_op == 17u && ((oz >> 8) & 0xFFu) != 0u) current *= saturate(texel);   /* after PREMODULATE */ \
    if (prev_op == 23u) {                                                                          \
      float4 l = u.stages[i > 0 ? i - 1 : 0].bump_l;                                               \
      texel.rgb *= saturate(prev_texel.b * l.x + l.y);                                             \
    }                                                                                              \
    run_stage(ox, oy, oz, texel, diffuse, specular, tfactor, current, temp);                       \
    prev_texel = texel;                                                                            \
    prev_ox = ox;                                                                                  \
  }

// Metal's blend factor (mtlhal::BlendFactor) for source s and destination d, as Metal's own blending applies it.
static float4 blend_factor(uint f, float4 s, float4 d) {
  switch (f) {
    case 0: return float4(0.0);
    case 2: return s;
    case 3: return 1.0 - s;
    case 4: return float4(s.a);
    case 5: return float4(1.0 - s.a);
    case 6: return d;
    case 7: return 1.0 - d;
    case 8: return float4(d.a);
    case 9: return float4(1.0 - d.a);
    case 10: { float a = min(s.a, 1.0 - d.a); return float4(a, a, a, 1.0); }   // source alpha saturated
    default: return float4(1.0);   // One (D3D8 has no blend colour)
  }
}

static float4 blend_operation(uint op, float4 s, float4 d) {
  switch (op) {
    case 1: return s - d;          // Subtract
    case 2: return d - s;          // ReverseSubtract
    default: return s + d;         // Add
  }
}

// The pipeline's blend (constant 39) done here, on the colour target's current value.
static float4 shader_blend(float4 src, float4 dst) {
  const uint w = kShaderBlendWord;
  src = saturate(src);   // a normalized target's fragment output, as Metal clamps it before blending
  const uint op_rgb = (w >> 11) & 7u, op_a = (w >> 24) & 7u;
  float3 rgb;
  if (op_rgb == 3u) rgb = min(src.rgb, dst.rgb);        // Min / Max take no factors
  else if (op_rgb == 4u) rgb = max(src.rgb, dst.rgb);
  else rgb = blend_operation(op_rgb, src * blend_factor((w >> 1) & 31u, src, dst),
                             dst * blend_factor((w >> 6) & 31u, src, dst)).rgb;
  float a;
  if (op_a == 3u) a = min(src.a, dst.a);
  else if (op_a == 4u) a = max(src.a, dst.a);
  else a = blend_operation(op_a, src * blend_factor((w >> 14) & 31u, src, dst),
                           dst * blend_factor((w >> 19) & 31u, src, dst)).a;
  return saturate(float4(rgb, a));
}

// DITHERENABLE (constant 38): the PlayStation's arithmetic with Microsoft's 4x4 ordered method. The colour as 8 bits,
// plus the 4x4 Bayer offset at (x & 3, y & 3) scaled to the channel's step (2^(8 - bits): -4..+3 for 5 bits, the
// PlayStation's table exactly; -2..+1 for 6), saturated, truncated to the channel's bits, written as that exact value.
constant uint kBayer4x4[16] = {0u, 8u, 2u, 10u, 12u, 4u, 14u, 6u, 3u, 11u, 1u, 9u, 15u, 7u, 13u, 5u};
static float3 dither_rgb(float3 c, float2 pixel) {
  const uint2 p = uint2(pixel) & 3u;
  const uint b = kBayer4x4[p.y * 4u + p.x];
  const uint3 bits = kDitherLayout == 1u ? uint3(5u, 6u, 5u) : uint3(5u, 5u, 5u);
  const uint3 step = uint3(1u) << (uint3(8u) - bits);
  const int3 offset = int3(b * step / 16u) - int3(step / 2u);
  const int3 v = clamp(int3(round(saturate(c) * 255.0)) + offset, 0, 255);
  const uint3 q = uint3(v) >> (uint3(8u) - bits);
  return float3(q) / float3((uint3(1u) << bits) - uint3(1u));
}

// Line pattern, alpha test, fog, the shader blend and dither, and the W depth: after the stage cascade or a pixel
// shader. `target`: the colour target's value (constant 39 only).
static FfpFragmentOut finish_fragment(float4 current, FfpVaryings in, constant FfpFragmentUniforms& u, float4 target) {
  if (kHasLinePattern) {
    // Pixels from the segment's first one along the major axis (the larger of the two offsets); the start vertex's
    // pixel is the one whose centre (integer D3D coordinates) is nearest.
    float2 d = abs(floor(in.position.xy) - floor(in.line_start + 0.5));
    uint n = uint(max(d.x, d.y)) / max(u.line_pattern.y, 1u);
    if (((u.line_pattern.x >> (n & 15u)) & 1u) == 0u) discard_fragment();
  }
  uint func = kFinishFixed ? kAlphaFunc : u.flags.y;
  if (func != 0u) {
    uint a = uint(round(saturate(current.a) * 255.0));
    uint ref = uint(round(as_type<float>(u.flags.z) * 255.0));
    bool pass;
    switch (func) {
      case 1: pass = false; break;          // NEVER
      case 2: pass = a < ref; break;        // LESS
      case 3: pass = a == ref; break;       // EQUAL
      case 4: pass = a <= ref; break;       // LESSEQUAL
      case 5: pass = a > ref; break;        // GREATER
      case 6: pass = a != ref; break;       // NOTEQUAL
      case 7: pass = a >= ref; break;       // GREATEREQUAL
      default: pass = true; break;          // ALWAYS
    }
    if (!pass) discard_fragment();
  }
  uint fflags = kFinishFixed ? kFsFlagsFixed : u.flags.w;
  if ((fflags & kFsFog) != 0) {
    float f = in.fog;
    if ((fflags & kFsTableFog) != 0) f = fog_factor(uint(u.fog.w), in.fog_depth, u.fog.x, u.fog.y, u.fog.z);
    current.rgb = mix(u.fog_color.rgb, current.rgb, saturate(f));
  }
  if (kShaderBlend) current = shader_blend(current, target);
  if (kDither) current.rgb = dither_rgb(current.rgb, in.position.xy);
  FfpFragmentOut out;
  out.color = current;
  if (kHasWDepth) {
    float d = saturate((in.wdepth - u.w_depth.x) * u.w_depth.y + u.w_depth.z);
    out.depth = mix(u.depth_range.x, u.depth_range.y, d);
  }
  return out;
}

fragment FfpFragmentOut engine_ffp_fs(FfpVaryings in [[stage_in]], float2 point_coord [[point_coord]],
                            float4 target_color [[color(0), function_constant(kShaderBlend)]],
                            constant FfpFragmentUniforms& u [[buffer(25)]],
                            array<sampler, 8> smp [[sampler(0)]],
                            array<texture2d<float>, 8> t2d [[texture(0)]],
                            array<texturecube<float>, 8> tcube [[texture(8)]],
                            array<texture3d<float>, 8> t3d [[texture(24)]],
                            array<texture2d<float>, 8> tcover [[texture(16)]]) {
  uint fflags = kFinishFixed ? kFsFlagsFixed : u.flags.w;
  bool flat_shading = (fflags & kFsFlatShading) != 0;
  float4 diffuse = saturate(in.diffuse);
  float4 specular = saturate(in.specular);
  if (kHasFlat && flat_shading) {
    diffuse = saturate(in.diffuse_flat);
    specular = saturate(in.specular_flat);
  }
  float4 tfactor = u.texture_factor;
  float4 current = diffuse;
  float4 temp = float4(0.0);
  uint active = kStagesFixed ? kSpecActive : u.flags.x;
  float4 prev_texel = float4(0.0);
  uint prev_ox = 0u;

  D3D8_STAGE(0, in.tc0)
  D3D8_STAGE(1, in.tc1)
  D3D8_STAGE(2, in.tc2)
  D3D8_STAGE(3, in.tc3)
  D3D8_STAGE(4, in.tc4)
  D3D8_STAGE(5, in.tc5)
  D3D8_STAGE(6, in.tc6)
  D3D8_STAGE(7, in.tc7)

  if ((fflags & kFsSpecularAdd) != 0) current.rgb = saturate(current.rgb + specular.rgb);
  return finish_fragment(current, in, u, kShaderBlend ? target_color : float4(0.0));
}

// ---------------------------------------------------------------------------
// Programmable vertex stage: interpreter for engine::VertexProgram
// (vs.1.x semantics). buffer(18): header uint4 (x = count) + one uint4 per
// instruction (see engine/vertex_program.h); buffer(17): float4 constants.
// ---------------------------------------------------------------------------
constant uint kVpTemps = 13;      // 12 shader temporaries + the macro scratch register
constant uint kVpOutputs = 13;
constant uint kVpMaxConstants = 256;

static float4 vp_swizzle(float4 v, uint sw) {
  return float4(v[sw & 3u], v[(sw >> 2) & 3u], v[(sw >> 4) & 3u], v[(sw >> 6) & 3u]);
}

// One vs.1.x machine: inputs, temporaries, outputs and the address register.
// The interpreter and the compiled programs (engine/src/program_msl.cpp) both run
// vp_step on it, so the instruction semantics have one implementation.
struct VpState {
  float4 v[16];
  float4 r[kVpTemps];
  float4 o[kVpOutputs];
  int a0;
};

static float4 vp_read(uint enc, thread const VpState& s, constant float4* c) {
  uint type = enc & 0xFu;
  int index = int((enc >> 4) & 0xFFu);
  float4 val = float4(0.0);
  if (type == 0u) {
    val = s.r[min(uint(index), kVpTemps - 1u)];
  } else if (type == 1u) {
    val = s.v[min(uint(index), 15u)];
  } else if (type == 2u) {
    if ((enc >> 21) & 1u) index += s.a0;
    val = (index >= 0 && uint(index) < kVpMaxConstants) ? c[index] : float4(0.0);
  }
  val = vp_swizzle(val, (enc >> 12) & 0xFFu);
  return ((enc >> 20) & 1u) ? -val : val;
}

static float vp_log2(float x) {
  float a = abs(x);
  return a == 0.0 ? -INFINITY : log2(a);
}

static float4 vp_execute(uint op, float4 s0, float4 s1, float4 s2) {
  switch (op) {
    case 1: return s0;                                                   // mov
    case 2: return s0 + s1;                                              // add
    case 3: return fma(s0, s1, s2);                                      // mad
    case 4: return s0 * s1;                                              // mul
    case 5: return float4(s0.w == 1.0 ? 1.0 : 1.0 / s0.w);               // rcp (scalar: .w after swizzle)
    case 6: { float a = abs(s0.w); return float4(a == 1.0 ? 1.0 : rsqrt(a)); }   // rsq
    case 7: return float4(dot(s0.xyz, s1.xyz));                          // dp3
    case 8: return float4(dot(s0, s1));                                  // dp4
    case 9: return min(s0, s1);                                          // min
    case 10: return max(s0, s1);                                         // max
    case 11: return select(float4(0.0), float4(1.0), s0 < s1);           // slt
    case 12: return select(float4(0.0), float4(1.0), s0 >= s1);          // sge
    case 13: return float4(exp2(s0.w));                                  // exp
    case 14: return float4(vp_log2(s0.w));                               // log
    case 15: {                                                           // lit
      float4 o = float4(1.0, 0.0, 0.0, 1.0);
      if (s0.x > 0.0) {
        o.y = s0.x;
        float p = clamp(s0.w, -128.0, 128.0);
        o.z = s0.y > 0.0 ? pow(s0.y, p) : (p == 0.0 ? 1.0 : 0.0);
      }
      return o;
    }
    case 16: return float4(1.0, s0.y * s1.y, s0.z, s1.w);                // dst
    case 17: return s0 - floor(s0);                                      // frc
    case 18: { float f = floor(s0.w); return float4(exp2(f), s0.w - f, exp2(s0.w), 1.0); }   // expp
    case 19: {                                                           // logp
      float a = abs(s0.w);
      if (a == 0.0) return float4(-INFINITY, 1.0, -INFINITY, 1.0);
      float e = floor(log2(a));
      return float4(e, a / exp2(e), log2(a), 1.0);
    }
    default: return float4(0.0);                                         // nop
  }
}

// Registers before the first instruction (inputs are fetched by the caller).
static void vp_begin(thread VpState& s) {
  for (uint i = 0; i < kVpTemps; ++i) s.r[i] = float4(0.0);
  for (uint i = 0; i < kVpOutputs; ++i) s.o[i] = float4(0.0, 0.0, 0.0, 1.0);
  s.o[1] = float4(1.0);   // oFog: no fog unless written
  s.o[3] = float4(1.0);   // oD0 defaults to white
  s.o[4] = float4(0.0);   // oD1 defaults to black
  s.o[2] = float4(NAN);   // oPts: unwritten = D3DRS_POINTSIZE (vp_finish)
  s.a0 = 0;
}

// One instruction (engine/vertex_program.h encoding).
__attribute__((always_inline)) static void vp_step(uint4 ins, thread VpState& s, constant float4* c) {
  uint op = ins.x & 0xFFu;
  uint dst_type = (ins.x >> 8) & 0xFu;
  uint dst_index = (ins.x >> 12) & 0xFFu;
  bool4 mask = bool4((ins.x >> 20) & 1u, (ins.x >> 21) & 1u, (ins.x >> 22) & 1u, (ins.x >> 23) & 1u);
  float4 a = vp_read(ins.y, s, c);
  float4 b = vp_read(ins.z, s, c);
  float4 d = vp_read(ins.w, s, c);
  if (op == 20u) {   // mova: a0 = floor(src.x)
    s.a0 = int(floor(a.x));
    return;
  }
  float4 res = vp_execute(op, a, b, d);
  if (dst_type == 0u) {
    uint i = min(dst_index, kVpTemps - 1u);
    s.r[i] = select(s.r[i], res, mask);
  } else if (dst_type == 4u) {
    uint i = min(dst_index, kVpOutputs - 1u);
    s.o[i] = select(s.o[i], res, mask);
  }
}

static FfpVertexOut vp_finish(thread const VpState& s, constant FfpVertexUniforms& u, device atomic_uint* clip_status,
                              device atomic_uint* clip_extents, constant uint* clip_plane_bits, bool record_clip) {
  FfpVertexOut out;
  float4 clip = s.o[0];
  write_clip_distances(out, u, clip);   // clip-space planes against oPos
  if (record_clip) record_clip_status(clip_status, clip_extents, clip_plane_bits, u, clip, clip, true);
  clip.z += u.misc.y * clip.w;   // D3DRS_ZBIAS
  out.position = clip;
  // oPts unwritten (NaN from vp_begin): D3DRS_POINTSIZE. No scaling with a vertex shader.
  out.point_size = point_size_final(u, isnan(s.o[2].x) ? u.misc.z : s.o[2].x, false, 0.0);
  out.diffuse = saturate(s.o[3]);
  out.specular = saturate(s.o[4]);
  if (kHasFlat) {
    out.diffuse_flat = out.diffuse;
    out.specular_flat = out.specular;
  }
  if (kHasTc0) out.tc0 = s.o[5];
  if (kHasTc1) out.tc1 = s.o[6];
  if (kHasTc2) out.tc2 = s.o[7];
  if (kHasTc3) out.tc3 = s.o[8];
  if (kHasTc4) out.tc4 = s.o[9];
  if (kHasTc5) out.tc5 = s.o[10];
  if (kHasTc6) out.tc6 = s.o[11];
  if (kHasTc7) out.tc7 = s.o[12];
  wrap_outputs(out);
  out.fog = saturate(s.o[1].x);
  out.fog_depth = abs(clip.w);
  depth_line_outputs(out, u);
  return out;
}

static FfpVertexOut vs_program_vertex(uint vid, thread const Streams& st, constant FfpVertexUniforms& u,
                                      constant float4* c, constant uint4* program, device atomic_uint* clip_status,
                                      device atomic_uint* clip_extents, constant uint* clip_plane_bits, bool clip) {
  VpState s;
  for (uint i = 0; i < 16; ++i) s.v[i] = fetch(u, st, i, vid, float4(0.0, 0.0, 0.0, 1.0));
  vp_begin(s);
  uint count = program[0].x;
  for (uint pc = 1; pc <= count; ++pc) vp_step(program[pc], s, c);
  return vp_finish(s, u, clip_status, clip_extents, clip_plane_bits, clip);
}

vertex FfpVertexOut engine_vs_program(uint vid [[vertex_id]], ENGINE_STREAM_ARGS,
                                      constant FfpVertexUniforms& u [[buffer(16)]],
                                      constant float4* c [[buffer(17)]],
                                      constant uint4* program [[buffer(18)]], ENGINE_LINE_ARGS) {
  ENGINE_STREAMS;
  if (kLineExtend) {
    FfpVertexOut e = vs_program_vertex(line_source(line_draw, line_indices, vid), st, u, c, program, nullptr, nullptr,
                                       nullptr, false);
    if (!line_end_extends(line_draw, vid)) return e;
    FfpVertexOut s = vs_program_vertex(line_source(line_draw, line_indices, vid - 1u), st, u, c, program, nullptr,
                                       nullptr, nullptr, false);
    return extend_line(s, e, u);
  }
  return vs_program_vertex(vid, st, u, c, program, nullptr, nullptr, nullptr, false);
}

// The clip-status pass's entry (no rasterization: void).
vertex void engine_vs_program_clip(uint vid [[vertex_id]], ENGINE_STREAM_ARGS,
                                   constant FfpVertexUniforms& u [[buffer(16)]],
                                   constant float4* c [[buffer(17)]],
                                   constant uint4* program [[buffer(18)]],
                                   device atomic_uint* clip_status [[buffer(20)]],
                                   constant uint* clip_plane_bits [[buffer(21)]],
                                   device atomic_uint* clip_extents [[buffer(24)]]) {
  ENGINE_STREAMS;
  vs_program_vertex(vid, st, u, c, program, clip_status, clip_extents, clip_plane_bits, true);
}

// ---------------------------------------------------------------------------
// Programmable pixel stage: interpreter for engine::PixelProgram (ps.1.x).
// buffer(18): header uint4 (x = count) + one uint4 per instruction (see
// engine/pixel_program.h); buffer(17): float4 constants c0-c7.
// ---------------------------------------------------------------------------
constant float kPpMaxValue = 8.0;

static float4 pp_modifier(float4 v, uint mod) {
  switch (mod) {
    case 1: return -v;                      // negate
    case 2: return v - 0.5;                 // _bias
    case 3: return -(v - 0.5);
    case 4: return 2.0 * v - 1.0;           // _bx2
    case 5: return -(2.0 * v - 1.0);
    case 6: return 1.0 - v;                 // 1 - x
    case 7: return 2.0 * v;                 // _x2 (ps.1.4)
    case 8: return -2.0 * v;
    default: return v;
  }
}

static float4 pp_read(uint enc, thread const float4* r, thread const float4* t, float4 v0, float4 v1,
                      constant float4* c, thread const float4* tc) {
  uint reg = enc & 7u;
  uint index = (enc >> 3) & 0xFu;
  float4 val;
  switch (reg) {
    case 0: val = r[min(index, 5u)]; break;
    case 1: val = t[min(index, 7u)]; break;
    case 2: val = index == 0u ? v0 : v1; break;
    case 3: val = c[min(index, 7u)]; break;
    case 4: val = tc[min(index, 7u)]; break;
    default: val = float4(0.0); break;
  }
  val = vp_swizzle(val, (enc >> 7) & 0xFFu);
  return pp_modifier(val, (enc >> 15) & 0xFu);
}

// Samples stage `stage`; `stage_projection` applies the stage's D3DTTFF_PROJECTED.
static float4 pp_sample(uint stage, float4 coords, bool stage_projection, constant FfpFragmentUniforms& u,
                        array<texture2d<float>, 8> t2d, array<texturecube<float>, 8> tcube,
                        array<texture3d<float>, 8> t3d, array<texture2d<float>, 8> tcover,
                        array<sampler, 8> smp) {
  uint ops_z = u.stages[stage].ops.z;
  float border = u.stages[stage].bump_l.z;
  if (!stage_projection) ops_z &= ~(1u << 16);
  float lod = as_type<float>(u.stages[stage].ops.w);
  switch (stage) {
    case 0: return sample_stage(0, ops_z, lod, t2d[0], tcube[0], t3d[0], tcover[0], border, smp[0], coords);
    case 1: return sample_stage(1, ops_z, lod, t2d[1], tcube[1], t3d[1], tcover[1], border, smp[1], coords);
    case 2: return sample_stage(2, ops_z, lod, t2d[2], tcube[2], t3d[2], tcover[2], border, smp[2], coords);
    case 3: return sample_stage(3, ops_z, lod, t2d[3], tcube[3], t3d[3], tcover[3], border, smp[3], coords);
    case 4: return sample_stage(4, ops_z, lod, t2d[4], tcube[4], t3d[4], tcover[4], border, smp[4], coords);
    case 5: return sample_stage(5, ops_z, lod, t2d[5], tcube[5], t3d[5], tcover[5], border, smp[5], coords);
    case 6: return sample_stage(6, ops_z, lod, t2d[6], tcube[6], t3d[6], tcover[6], border, smp[6], coords);
    default: return sample_stage(7, ops_z, lod, t2d[7], tcube[7], t3d[7], tcover[7], border, smp[7], coords);
  }
}

static float4 pp_project(float4 v, uint mode) {
  if (mode == 2u && v.z != 0.0) v.xy /= v.z;   // _dz
  if (mode == 3u && v.w != 0.0) v.xy /= v.w;   // _dw
  return v;
}

// The pixel machine's registers (shared by the interpreter and compiled programs).
struct PpState {
  float4 r[6];
  float4 t[8];
  float4 acc;   // matrix rows (texm3x2 / texm3x3)
  float4 eye;   // .w of the matrix rows (texm3x3vspec)
  float4 v0, v1;
  float4 tc[8];
};

static PpState pp_begin(FfpVaryings in, constant FfpFragmentUniforms& u, float2 point_coord) {
  PpState s;
  uint fflags = kFinishFixed ? kFsFlagsFixed : u.flags.w;
  bool flat_shading = (fflags & kFsFlatShading) != 0;
  s.v0 = saturate(in.diffuse);
  s.v1 = saturate(in.specular);
  if (kHasFlat && flat_shading) {
    s.v0 = saturate(in.diffuse_flat);
    s.v1 = saturate(in.specular_flat);
  }
  // Pixel programs are specialized with all eight sets; guarded for the compiler.
  for (uint i = 0; i < 8; ++i) s.tc[i] = float4(0.0);
  if (kHasTc0) s.tc[0] = in.tc0;
  if (kHasTc1) s.tc[1] = in.tc1;
  if (kHasTc2) s.tc[2] = in.tc2;
  if (kHasTc3) s.tc[3] = in.tc3;
  if (kHasTc4) s.tc[4] = in.tc4;
  if (kHasTc5) s.tc[5] = in.tc5;
  if (kHasTc6) s.tc[6] = in.tc6;
  if (kHasTc7) s.tc[7] = in.tc7;
  if (kHasWrap0) s.tc[0] = wrap_select(s.tc[0], in.wtc0, kWrap0);
  if (kHasWrap1) s.tc[1] = wrap_select(s.tc[1], in.wtc1, kWrap1);
  if (kHasWrap2) s.tc[2] = wrap_select(s.tc[2], in.wtc2, kWrap2);
  if (kHasWrap3) s.tc[3] = wrap_select(s.tc[3], in.wtc3, kWrap3);
  if (kHasWrap4) s.tc[4] = wrap_select(s.tc[4], in.wtc4, kWrap4);
  if (kHasWrap5) s.tc[5] = wrap_select(s.tc[5], in.wtc5, kWrap5);
  if (kHasWrap6) s.tc[6] = wrap_select(s.tc[6], in.wtc6, kWrap6);
  if (kHasWrap7) s.tc[7] = wrap_select(s.tc[7], in.wtc7, kWrap7);
  if (kPointSprite)
    for (uint i = 0; i < 8; ++i) s.tc[i] = float4(point_coord, 0.0, 1.0);
  for (uint i = 0; i < 6; ++i) s.r[i] = float4(0.0);
  for (uint i = 0; i < 8; ++i) s.t[i] = float4(0.0);
  s.acc = float4(0.0, 0.0, 0.0, 1.0);
  s.eye = float4(0.0);
  return s;
}

// One instruction (engine/pixel_program.h encoding). The interpreter passes it
// from a buffer; a compiled program (engine/src/program_msl.cpp) passes it
// as a literal, so the compiler folds every switch below into straight-line code.
__attribute__((always_inline))
static void pp_execute(uint4 ins, thread PpState& s, constant float4* c, constant FfpFragmentUniforms& u,
                       array<texture2d<float>, 8> t2d, array<texturecube<float>, 8> tcube,
                       array<texture3d<float>, 8> t3d, array<texture2d<float>, 8> tcover,
                       array<sampler, 8> smp) {
  uint op = ins.x & 0xFFu;
  uint dst_reg = (ins.x >> 8) & 7u;
  uint dst_index = (ins.x >> 11) & 7u;
  bool4 mask = bool4((ins.x >> 14) & 1u, (ins.x >> 15) & 1u, (ins.x >> 16) & 1u, (ins.x >> 17) & 1u);
  float scale = exp2(float(int((ins.x >> 18) & 7u) - 4));
  bool sat = ((ins.x >> 21) & 1u) != 0;
  uint stage = (ins.x >> 22) & 0xFu;
  uint project = (ins.x >> 26) & 3u;
  bool sat_coords = ((ins.x >> 28) & 1u) != 0;
  float4 a = pp_read(ins.y, s.r, s.t, s.v0, s.v1, c, s.tc);
  float4 b = pp_read(ins.z, s.r, s.t, s.v0, s.v1, c, s.tc);
  float4 d = pp_read(ins.w, s.r, s.t, s.v0, s.v1, c, s.tc);
  float4 m = u.stages[min(stage, 7u)].bump;
  float4 res = float4(0.0);
  bool arithmetic = false;
  switch (op) {
    case 1: res = a; arithmetic = true; break;                                   // mov
    case 2: res = a + b; arithmetic = true; break;                               // add
    case 3: res = a * b; arithmetic = true; break;                               // mul
    case 4: res = fma(a, b, d); arithmetic = true; break;                        // mad
    case 5: res = a * b + (1.0 - a) * d; arithmetic = true; break;               // lrp
    case 6: res = float4(dot(a.xyz, b.xyz)); arithmetic = true; break;           // dp3
    case 7: res = float4(dot(a, b)); arithmetic = true; break;                   // dp4
    case 8: res = select(d, b, a > 0.5); arithmetic = true; break;               // cnd
    case 9: res = select(d, b, a >= 0.0); arithmetic = true; break;              // cmp
    case 10:                                                                     // bem
      res = float4(a.r + m.x * b.r + m.z * b.g, a.g + m.y * b.r + m.w * b.g, 0.0, 0.0);
      arithmetic = true;
      break;
    case 11: res = pp_sample(stage, pp_project(a, project), project == 0u, u, t2d, tcube, t3d, tcover, smp); break;   // texld
    case 12:                                                                     // texcrd / texcoord
      res = pp_project(a, project);
      if (sat_coords) res = float4(saturate(res.xyz), 1.0);
      break;
    case 13:                                                                     // texkill
      if (any(a.xyz < 0.0)) discard_fragment();
      return;
    case 14: case 15: {                                                          // texbem, texbeml
      float4 coords = s.tc[stage];
      coords.x += m.x * a.r + m.z * a.g;
      coords.y += m.y * a.r + m.w * a.g;
      res = pp_sample(stage, coords, false, u, t2d, tcube, t3d, tcover, smp);
      if (op == 15u) {
        float4 l = u.stages[stage].bump_l;
        res.rgb *= saturate(a.b * l.x + l.y);
      }
      break;
    }
    case 16: res = pp_sample(stage, float4(a.a, a.r, 0.0, 1.0), false, u, t2d, tcube, t3d, tcover, smp); break;     // texreg2ar
    case 17: res = pp_sample(stage, float4(a.g, a.b, 0.0, 1.0), false, u, t2d, tcube, t3d, tcover, smp); break;     // texreg2gb
    case 18: res = pp_sample(stage, float4(a.rgb, 1.0), false, u, t2d, tcube, t3d, tcover, smp); break;             // texreg2rgb
    case 19: {                                                                   // matrix row
      float row_value = dot(b.xyz, a.xyz);   // src1 = the row's coordinate set
      s.acc[min(dst_index, 2u)] = row_value;
      s.eye[min(dst_index, 2u)] = b.w;
      return;
    }
    case 20: res = pp_sample(stage, float4(s.acc.xyz, 1.0), false, u, t2d, tcube, t3d, tcover, smp); break;         // texm3x?tex
    case 21: case 22: {                                                          // texm3x3spec / vspec
      float3 n = s.acc.xyz;
      float3 e = op == 21u ? a.xyz : s.eye.xyz;
      float nn = dot(n, n);
      float3 refl = nn != 0.0 ? 2.0 * n * dot(n, e) / nn - e : -e;
      res = pp_sample(stage, float4(refl, 1.0), false, u, t2d, tcube, t3d, tcover, smp);
      break;
    }
    case 23: res = float4(s.acc.xyz, 1.0); break;                                // texm3x3
    case 24: res = float4(dot(s.tc[stage].xyz, a.xyz)); break;                  // texdp3
    case 25: res = pp_sample(stage, float4(dot(s.tc[stage].xyz, a.xyz), 0.0, 0.0, 1.0), false, u, t2d, tcube, t3d, tcover, smp); break;
    default: return;                                                             // nop
  }
  if (arithmetic) {
    res *= scale;
    res = sat ? saturate(res) : clamp(res, -kPpMaxValue, kPpMaxValue);
  }
  if (dst_reg == 0u) {
    uint i = min(dst_index, 5u);
    s.r[i] = select(s.r[i], res, mask);
  } else if (dst_reg == 1u) {
    uint i = min(dst_index, 7u);
    s.t[i] = select(s.t[i], res, mask);
  }
}

fragment FfpFragmentOut engine_ps_program(FfpVaryings in [[stage_in]], float2 point_coord [[point_coord]],
                                  float4 target_color [[color(0), function_constant(kShaderBlend)]],
                                  constant FfpFragmentUniforms& u [[buffer(25)]],
                                  constant float4* c [[buffer(26)]],
                                  constant uint4* program [[buffer(27)]],
                                  array<sampler, 8> smp [[sampler(0)]],
                                  array<texture2d<float>, 8> t2d [[texture(0)]],
                                  array<texturecube<float>, 8> tcube [[texture(8)]],
                            array<texture3d<float>, 8> t3d [[texture(24)]],
                                  array<texture2d<float>, 8> tcover [[texture(16)]]) {
  PpState s = pp_begin(in, u, point_coord);
  uint count = program[0].x;
  for (uint pc = 1; pc <= count; ++pc) pp_execute(program[pc], s, c, u, t2d, tcube, t3d, tcover, smp);
  return finish_fragment(saturate(s.r[0]), in, u, kShaderBlend ? target_color : float4(0.0));
}

// ---------------------------------------------------------------------------
// Present pass: the back buffer drawn into the drawable (scaled, letterboxed
// by the viewport, format converted by sampling). One triangle covers the
// viewport; uv_rect is the source region in normalized coordinates.
//   vertex   buffer(0)   float4 uv_rect (u0, v0, u1, v1)
//   fragment texture(0)  the back buffer; sampler 0 of the mtlhal table
// ---------------------------------------------------------------------------
struct PresentOut {
  float4 position [[position]];
  float2 uv;
};

vertex PresentOut engine_present_vs(uint vid [[vertex_id]], constant float4& uv_rect [[buffer(0)]]) {
  float2 t = float2(float((vid << 1) & 2), float(vid & 2));   // (0,0) (2,0) (0,2)
  PresentOut out;
  out.position = float4(t.x * 2.0 - 1.0, 1.0 - t.y * 2.0, 0.0, 1.0);
  out.uv = uv_rect.xy + (uv_rect.zw - uv_rect.xy) * t;
  return out;
}

fragment float4 engine_present_fs(PresentOut in [[stage_in]], texture2d<float> source [[texture(0)]],
                                  sampler smp [[sampler(0)]]) {
  return float4(source.sample(smp, in.uv).rgb, 1.0);
}

// The present pass through a gamma ramp (DOCS/MTLPRESENT.html §5; the SDK's Gamma Controls): each component of the
// frame buffer indexes the 256-entry table and the table's 16-bit value replaces it.
fragment float4 engine_present_gamma_fs(PresentOut in [[stage_in]], texture2d<float> source [[texture(0)]],
                                        sampler smp [[sampler(0)]],
                                        constant ushort4* ramp [[buffer(28)]]) {
  const float3 c = saturate(source.sample(smp, in.uv).rgb);
  const uint3 i = uint3(rint(c * 255.0));
  return float4(float(ramp[i.r].r), float(ramp[i.g].g), float(ramp[i.b].b), 65535.0) / 65535.0;
}

// The device cursor (DOCS/MTLMOUSE.html §5), drawn by mtlhal over each shown frame: the viewport is the cursor's rect
// clipped to the drawable; the constants hold its unclipped origin and the image's size over the drawn size, so each
// fragment reads the image pixel under it (nearest, exact at 1:1). The SDK's cursor alpha is 0 or 1: alpha-tested.
struct CursorOut {
  float4 position [[position]];
};

vertex CursorOut engine_cursor_vs(uint vid [[vertex_id]]) {
  const float2 t = float2(float((vid << 1) & 2), float(vid & 2));   // (0,0) (2,0) (0,2): covers the viewport
  CursorOut out;
  out.position = float4(t.x * 2.0 - 1.0, 1.0 - t.y * 2.0, 0.0, 1.0);
  return out;
}

struct CursorPlace {
  float2 origin;
  float2 scale;
};

fragment float4 engine_cursor_fs(CursorOut in [[stage_in]], texture2d<float> image [[texture(0)]],
                                 constant CursorPlace& place [[buffer(28)]]) {
  const uint2 size = uint2(image.get_width(), image.get_height());
  const float2 at = max(floor((in.position.xy - place.origin) * place.scale), float2(0.0));
  const float4 c = image.read(min(uint2(at), size - 1));
  if (c.a < 0.5) discard_fragment();
  return float4(c.rgb, 1.0);
}

// The palette expansion pass (MTLPLUT.html §5 step 3): the index at this pixel of the level (read exactly, never
// filtered), its entry (PALETTEENTRY bytes: red, green, blue, flags), the alpha from the flags, the texel (A8P8) or 1.
// Layout: engine::PaletteExpandUniforms.
struct PaletteExpand {
  uint level;
  uint alpha;   // engine::PaletteAlpha: 0 opaque, 1 entries, 2 texel
  uint2 pad;
  uint entries[256];
};

fragment float4 engine_palette_fs(PresentOut in [[stage_in]], texture2d<uint> indices [[texture(0)]],
                                  constant PaletteExpand& u [[buffer(28)]]) {
  const uint4 t = indices.read(uint2(in.position.xy), u.level);
  const float4 c = unpack_unorm4x8_to_float(u.entries[t.r & 255u]);
  const float a = u.alpha == 1u ? c.a : (u.alpha == 2u ? float(t.g) / 255.0 : 1.0);
  return float4(c.rgb, a);
}

// The blit pass (DOCS/D3D7_HISTORY.html 2026-11-02 "The engine blit pass (hop table, built)"): engine_present_vs's
// triangle over the destination rect, all four channels of the source (a blit copies alpha; the present pass writes 1),
// sampled as the pass's sampler says (nearest).
fragment float4 engine_blit_fs(PresentOut in [[stage_in]], texture2d<float> source [[texture(0)]],
                               sampler smp [[sampler(0)]]) {
  return source.sample(smp, in.uv);
}
