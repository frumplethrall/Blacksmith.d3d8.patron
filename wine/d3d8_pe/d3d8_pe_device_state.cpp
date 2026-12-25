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

HRESULT STDMETHODCALLTYPE DeviceObject::GetLight(DWORD idx, D3DLIGHT8 *lt) {
    if (!lt) return D3DERR_INVALIDCALL;
    p_d3d8_wire_handle_req_t req{dev_h_, idx};
    p_d3d8_wire_light_t rep;
    if (!rpc_call(P_D3D8_OP_LIGHT_GET, req, rep)) return D3DERR_INVALIDCALL;
    lt->Type = static_cast<D3DLIGHTTYPE>(rep.type);
    copy_c4_from(rep.diffuse, lt->Diffuse);
    copy_c4_from(rep.specular, lt->Specular);
    copy_c4_from(rep.ambient, lt->Ambient);
    lt->Position.x = rep.pos[0];
    lt->Position.y = rep.pos[1];
    lt->Position.z = rep.pos[2];
    lt->Direction.x = rep.dir[0];
    lt->Direction.y = rep.dir[1];
    lt->Direction.z = rep.dir[2];
    lt->Range = rep.range;
    lt->Falloff = rep.falloff;
    lt->Attenuation0 = rep.atten0;
    lt->Attenuation1 = rep.atten1;
    lt->Attenuation2 = rep.atten2;
    lt->Theta = rep.theta;
    lt->Phi = rep.phi;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::LightEnable(DWORD idx, WINBOOL enable) {
    p_d3d8_wire_rs_req_t req{dev_h_, idx, enable ? 1u : 0u, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_LIGHT_ENABLE, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetLightEnable(DWORD idx, WINBOOL *enable) {
    if (!enable) return D3DERR_INVALIDCALL;
    p_d3d8_wire_rs_req_t req{dev_h_, idx, 0u, 1u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_LIGHT_ENABLE, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    *enable = (rep.value != 0u) ? TRUE : FALSE;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetClipPlane(DWORD idx, const float *plane) {
    if (!plane) return D3DERR_INVALIDCALL;
    p_d3d8_wire_clip_plane_t req{dev_h_, idx, 0u, 0u, {plane[0], plane[1], plane[2], plane[3]}};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_CLIP_PLANE_SET, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetClipPlane(DWORD idx, float *plane) {
    if (!plane) return D3DERR_INVALIDCALL;
    p_d3d8_wire_handle_req_t req{dev_h_, idx};
    p_d3d8_wire_clip_plane_t rep;
    if (!rpc_call(P_D3D8_OP_CLIP_PLANE_GET, req, rep)) return D3DERR_INVALIDCALL;
    for (uint32_t i = 0u; i < 4u; ++i) plane[i] = rep.plane[i];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetClipStatus(const D3DCLIPSTATUS8 *st) {
    if (!st) return D3DERR_INVALIDCALL;
    clip_status_.ClipUnion = st->ClipUnion;
    clip_status_.ClipIntersection = st->ClipIntersection;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetClipStatus(D3DCLIPSTATUS8 *st) {
    if (!st) return D3DERR_INVALIDCALL;
    st->ClipUnion = clip_status_.ClipUnion;
    st->ClipIntersection = clip_status_.ClipIntersection;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetRenderState(D3DRENDERSTATETYPE st, DWORD val) {
    p_d3d8_wire_rs_req_t req{dev_h_, static_cast<uint32_t>(st), val, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_RS_SET, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetRenderState(D3DRENDERSTATETYPE st, DWORD *val) {
    if (!val) return D3DERR_INVALIDCALL;
    p_d3d8_wire_rs_req_t req{dev_h_, static_cast<uint32_t>(st), 0u, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_RS_GET, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    *val = rep.value;
    return D3D_OK;
}

namespace {

HRESULT sb_rpc(uint32_t dev_h, uint32_t cmd, uint32_t val, DWORD *out_tok) noexcept {
    p_d3d8_wire_rs_req_t req{dev_h, cmd, val, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_SB_CMD, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    if (out_tok) *out_tok = rep.value;
    return D3D_OK;
}

} // namespace

HRESULT STDMETHODCALLTYPE DeviceObject::BeginStateBlock() {
    HRESULT hr = sb_rpc(dev_h_, 0u, 0u, nullptr);
    if (SUCCEEDED(hr)) recording_sb_ = true;
    return hr;
}

HRESULT STDMETHODCALLTYPE DeviceObject::EndStateBlock(DWORD *token) {
    if (!token) return D3DERR_INVALIDCALL;
    HRESULT hr = sb_rpc(dev_h_, 1u, 0u, token);
    if (SUCCEEDED(hr)) recording_sb_ = false;
    return hr;
}

HRESULT STDMETHODCALLTYPE DeviceObject::ApplyStateBlock(DWORD token) {
    return sb_rpc(dev_h_, 3u, token, nullptr);
}

HRESULT STDMETHODCALLTYPE DeviceObject::CaptureStateBlock(DWORD token) {
    return sb_rpc(dev_h_, 4u, token, nullptr);
}

HRESULT STDMETHODCALLTYPE DeviceObject::DeleteStateBlock(DWORD token) {
    return sb_rpc(dev_h_, 5u, token, nullptr);
}

HRESULT STDMETHODCALLTYPE DeviceObject::CreateStateBlock(D3DSTATEBLOCKTYPE type, DWORD *token) {
    if (!token) return D3DERR_INVALIDCALL;
    return sb_rpc(dev_h_, 2u, static_cast<uint32_t>(type), token);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetTexture(DWORD stage, IDirect3DBaseTexture8 **out) {
    if (stage >= 8u || !out) return D3DERR_INVALIDCALL;
    *out = bound_tex_[stage];
    if (*out) (*out)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetTexture(DWORD stage, IDirect3DBaseTexture8 *tex) {
    if (stage >= 8u) return D3DERR_INVALIDCALL;
    uint32_t th = 0u;
    if (!tex_host_handle(tex, th)) return D3DERR_INVALIDCALL;
    p_d3d8_wire_tss_req_t req{dev_h_, stage, 1u, th};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_TEX_BIND, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    if (!recording_sb_) {
        if (tex) tex->AddRef();
        if (bound_tex_[stage]) bound_tex_[stage]->Release();
        bound_tex_[stage] = tex;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetTextureStageState(DWORD stage,
                                                             D3DTEXTURESTAGESTATETYPE type,
                                                             DWORD *val) {
    if (!val) return D3DERR_INVALIDCALL;
    p_d3d8_wire_tss_req_t req{dev_h_, stage, static_cast<uint32_t>(type), 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_TSS_GET, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    *val = rep.value;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetTextureStageState(DWORD stage,
                                                             D3DTEXTURESTAGESTATETYPE type,
                                                             DWORD val) {
    p_d3d8_wire_tss_req_t req{dev_h_, stage, static_cast<uint32_t>(type), val};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_TSS_SET, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::ValidateDevice(DWORD *passes) {
    if (!passes) return D3DERR_INVALIDCALL;
    *passes = 1u;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetInfo(DWORD, void *, DWORD) { return S_FALSE; }

} // namespace d3d8::pe
