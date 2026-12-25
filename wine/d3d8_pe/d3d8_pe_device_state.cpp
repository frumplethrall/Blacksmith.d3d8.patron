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

HRESULT STDMETHODCALLTYPE DeviceObject::SetViewport(const D3DVIEWPORT8 *vp) {
    if (!vp) return D3DERR_INVALIDCALL;
    p_d3d8_wire_viewport_t req{dev_h_, vp->X, vp->Y, vp->Width, vp->Height, 0u, vp->MinZ, vp->MaxZ};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_VIEWPORT_SET, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetViewport(D3DVIEWPORT8 *vp) {
    if (!vp) return D3DERR_INVALIDCALL;
    p_d3d8_wire_handle_req_t req{dev_h_, 0u};
    p_d3d8_wire_viewport_t rep;
    if (!rpc_call(P_D3D8_OP_VIEWPORT_GET, req, rep)) return D3DERR_INVALIDCALL;
    vp->X = rep.x;
    vp->Y = rep.y;
    vp->Width = rep.width;
    vp->Height = rep.height;
    vp->MinZ = rep.min_z;
    vp->MaxZ = rep.max_z;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetMaterial(const D3DMATERIAL8 *mat) {
    if (!mat) return D3DERR_INVALIDCALL;
    p_d3d8_wire_material_t req;
    req.dev_h = dev_h_;
    req.reserved = 0u;
    copy_c4_to(mat->Diffuse, req.diffuse);
    copy_c4_to(mat->Ambient, req.ambient);
    copy_c4_to(mat->Specular, req.specular);
    copy_c4_to(mat->Emissive, req.emissive);
    req.power = mat->Power;
    req.pad = 0.0f;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_MATERIAL_SET, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetMaterial(D3DMATERIAL8 *mat) {
    if (!mat) return D3DERR_INVALIDCALL;
    p_d3d8_wire_handle_req_t req{dev_h_, 0u};
    p_d3d8_wire_material_t rep;
    if (!rpc_call(P_D3D8_OP_MATERIAL_GET, req, rep)) return D3DERR_INVALIDCALL;
    copy_c4_from(rep.diffuse, mat->Diffuse);
    copy_c4_from(rep.ambient, mat->Ambient);
    copy_c4_from(rep.specular, mat->Specular);
    copy_c4_from(rep.emissive, mat->Emissive);
    mat->Power = rep.power;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetLight(DWORD idx, const D3DLIGHT8 *lt) {
    if (!lt) return D3DERR_INVALIDCALL;
    p_d3d8_wire_light_t req;
    req.dev_h = dev_h_;
    req.index = idx;
    req.type = static_cast<uint32_t>(lt->Type);
    req.reserved = 0u;
    copy_c4_to(lt->Diffuse, req.diffuse);
    copy_c4_to(lt->Specular, req.specular);
    copy_c4_to(lt->Ambient, req.ambient);
    req.pos[0] = lt->Position.x;
    req.pos[1] = lt->Position.y;
    req.pos[2] = lt->Position.z;
    req.range = lt->Range;
    req.dir[0] = lt->Direction.x;
    req.dir[1] = lt->Direction.y;
    req.dir[2] = lt->Direction.z;
    req.falloff = lt->Falloff;
    req.atten0 = lt->Attenuation0;
    req.atten1 = lt->Attenuation1;
    req.atten2 = lt->Attenuation2;
    req.theta = lt->Theta;
    req.phi = lt->Phi;
    req.pad = 0.0f;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_LIGHT_SET, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

} // namespace d3d8::pe
