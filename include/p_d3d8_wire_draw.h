/*
 * d3d8.patron/include/p_d3d8_wire_draw.h
 * Pure-C23 Group E (Kind 6) state, state-block, clear, draw, patch, and RT
 * readback POD wire contracts shared by arm64 d3d8.patron and i386 d3d8.dll.
 * ZERO static inline, ZERO C++ types, ZERO Win32/Metal/OS dependencies.
 */
#ifndef P_D3D8_WIRE_DRAW_H
#define P_D3D8_WIRE_DRAW_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct p_d3d8_wire_clear_req {
    uint64_t rects_ptr; /* qword 0: optional BS_WPB_PTR_MASK_IN(0u) int32_t[4*rect_count] */
    uint32_t dev_h, rect_count, flags, color;
    float    z;
    uint32_t stencil;
} p_d3d8_wire_clear_req_t;
typedef struct p_d3d8_wire_rs_req {
    uint32_t dev_h, state, value, flags;
} p_d3d8_wire_rs_req_t;
typedef struct p_d3d8_wire_tss_req {
    uint32_t dev_h, stage, type, value;
} p_d3d8_wire_tss_req_t;
typedef struct p_d3d8_wire_xform_req {
    uint32_t dev_h, xform_type, flags, reserved;
    float    m[16];
} p_d3d8_wire_xform_req_t;
typedef struct p_d3d8_wire_viewport {
    uint32_t dev_h, x, y, width, height, reserved;
    float    min_z, max_z;
} p_d3d8_wire_viewport_t;
typedef struct p_d3d8_wire_material {
    uint32_t dev_h, reserved;
    float    diffuse[4], ambient[4], specular[4], emissive[4];
    float    power, pad;
} p_d3d8_wire_material_t;
typedef struct p_d3d8_wire_light {
    uint32_t dev_h, index, type, reserved;
    float    diffuse[4], specular[4], ambient[4];
    float    pos[3], range, dir[3], falloff;
    float    atten0, atten1, atten2, theta, phi, pad;
} p_d3d8_wire_light_t;
typedef struct p_d3d8_wire_clip_plane {
    uint32_t dev_h, index, flags, reserved;
    float    plane[4];
} p_d3d8_wire_clip_plane_t;
typedef struct p_d3d8_wire_stream_req {
    uint32_t dev_h, stream, buf_h, stride;
} p_d3d8_wire_stream_req_t;
typedef struct p_d3d8_wire_draw_req {
    uint32_t dev_h, prim_type, start_or_min, prim_count;
    uint32_t num_verts, start_index, base_vtx, flags;
} p_d3d8_wire_draw_req_t;
typedef struct p_d3d8_wire_draw_up_req {
    uint64_t vtx_ptr; /* qword 0: BS_WPB_PTR_MASK_IN(0u) */
    uint64_t idx_ptr; /* qword 1: BS_WPB_PTR_MASK_IN(1u) for DrawIndexedPrimitiveUP */
    uint32_t dev_h, prim_type, prim_count, vtx_stride;
    uint32_t min_vtx, num_verts, idx_fmt, vtx_bytes;
    uint32_t idx_bytes, reserved;
} p_d3d8_wire_draw_up_req_t;
typedef struct p_d3d8_wire_proc_vtx_req {
    uint32_t dev_h, src_start, dst_idx, vtx_count;
    uint32_t dst_vb_h, flags, reserved, pad;
} p_d3d8_wire_proc_vtx_req_t;
typedef struct p_d3d8_wire_patch_req {
    uint64_t segs_ptr; /* qword 0: BS_WPB_PTR_MASK_IN(0u) float[4] or float[3] */
    uint32_t dev_h, handle, kind, start_vtx;
    uint32_t width, height, stride, basis;
    uint32_t order, has_info, reserved, pad;
} p_d3d8_wire_patch_req_t;
typedef struct p_d3d8_wire_readback_req {
    uint64_t dst_ptr; /* qword 0: BS_WPB_PTR_MASK_IN(0u) host-writable guest buffer */
    uint32_t dev_h, width, height, row_pitch;
    uint32_t byte_size, flags;
} p_d3d8_wire_readback_req_t;

static_assert(sizeof(p_d3d8_wire_clear_req_t) == 32u, "clear_req must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_rs_req_t) == 16u, "rs_req must be 16 bytes");
static_assert(sizeof(p_d3d8_wire_tss_req_t) == 16u, "tss_req must be 16 bytes");
static_assert(sizeof(p_d3d8_wire_xform_req_t) == 80u, "xform_req must be 80 bytes");
static_assert(sizeof(p_d3d8_wire_viewport_t) == 32u, "viewport must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_material_t) == 80u, "material must be 80 bytes");
static_assert(sizeof(p_d3d8_wire_light_t) == 120u, "light must be 120 bytes");
static_assert(sizeof(p_d3d8_wire_clip_plane_t) == 32u, "clip_plane must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_stream_req_t) == 16u, "stream_req must be 16 bytes");
static_assert(sizeof(p_d3d8_wire_draw_req_t) == 32u, "draw_req must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_draw_up_req_t) == 56u, "draw_up_req must be 56 bytes");
static_assert(sizeof(p_d3d8_wire_proc_vtx_req_t) == 32u, "proc_vtx_req must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_patch_req_t) == 56u, "patch_req must be 56 bytes");
static_assert(sizeof(p_d3d8_wire_readback_req_t) == 32u, "readback_req must be 32 bytes");

#ifdef __cplusplus
}
#endif
#endif /* P_D3D8_WIRE_DRAW_H */
