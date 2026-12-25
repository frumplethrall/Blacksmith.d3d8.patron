/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device_state.cpp
 * Freestanding C++20 i386 COM implementation of IDirect3DDevice8 transforms,
 * viewport, material, lights, clip planes/status, RS, TSS, textures, and state blocks.
 */
#include "d3d8_pe_device.hpp"
#include "d3d8_pe_conv.hpp"
#include "d3d8_pe_textures.hpp"
#include "d3d8_pe_volume.hpp"

namespace d3d8::pe {
namespace {

void copy_c4_to(const D3DCOLORVALUE &c, float dst[4]) noexcept {
    dst[0] = c.r;
    dst[1] = c.g;
    dst[2] = c.b;
    dst[3] = c.a;
}

void copy_c4_from(const float src[4], D3DCOLORVALUE &c) noexcept {
    c.r = src[0];
    c.g = src[1];
    c.b = src[2];
    c.a = src[3];
}

void mat_to_wire(const D3DMATRIX &m, float dst[16]) noexcept {
    for (uint32_t r = 0u; r < 4u; ++r) {
        for (uint32_t c = 0u; c < 4u; ++c) dst[r * 4u + c] = m.m[r][c];
    }
}

void mat_from_wire(const float src[16], D3DMATRIX &m) noexcept {
    for (uint32_t r = 0u; r < 4u; ++r) {
        for (uint32_t c = 0u; c < 4u; ++c) m.m[r][c] = src[r * 4u + c];
    }
}

bool tex_host_handle(IDirect3DBaseTexture8 *tex, uint32_t &out_h) noexcept {
    if (!tex) {
        out_h = 0u;
        return true;
    }
    D3DRESOURCETYPE t = tex->GetType();
    if (t == D3DRTYPE_TEXTURE) {
        out_h = static_cast<Texture2DObject *>(tex)->handle();
        return true;
    }
    if (t == D3DRTYPE_CUBETEXTURE) {
        out_h = static_cast<CubeTextureObject *>(tex)->handle();
        return true;
    }
    if (t == D3DRTYPE_VOLUMETEXTURE) {
        out_h = static_cast<VolumeTextureObject *>(tex)->handle();
        return true;
    }
    return false;
}

} // namespace

HRESULT STDMETHODCALLTYPE DeviceObject::SetTransform(D3DTRANSFORMSTATETYPE st,
                                                     const D3DMATRIX *m) {
    if (!m) return D3DERR_INVALIDCALL;
    p_d3d8_wire_xform_req_t req;
    req.dev_h = dev_h_;
    req.xform_type = static_cast<uint32_t>(st);
    req.flags = 0u;
    req.reserved = 0u;
    mat_to_wire(*m, req.m);
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_XFORM_SET, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetTransform(D3DTRANSFORMSTATETYPE st, D3DMATRIX *m) {
    if (!m) return D3DERR_INVALIDCALL;
    p_d3d8_wire_xform_req_t req;
    req.dev_h = dev_h_;
    req.xform_type = static_cast<uint32_t>(st);
    req.flags = 0u;
    req.reserved = 0u;
    for (uint32_t i = 0u; i < 16u; ++i) req.m[i] = 0.0f;
    p_d3d8_wire_xform_req_t rep;
    if (!rpc_call(P_D3D8_OP_XFORM_GET, req, rep)) return D3DERR_INVALIDCALL;
    mat_from_wire(rep.m, *m);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::MultiplyTransform(D3DTRANSFORMSTATETYPE st,
                                                          const D3DMATRIX *m) {
    if (!m) return D3DERR_INVALIDCALL;
    p_d3d8_wire_xform_req_t req;
    req.dev_h = dev_h_;
    req.xform_type = static_cast<uint32_t>(st);
    req.flags = 1u;
    req.reserved = 0u;
    mat_to_wire(*m, req.m);
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_XFORM_SET, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

} // namespace d3d8::pe
