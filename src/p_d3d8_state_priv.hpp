/*
 * d3d8.patron/src/p_d3d8_state_priv.hpp
 * Internal DX8.0/8.1 DeviceState, StateBlock, and StateMgr::Impl structures
 * shared strictly between p_d3d8_state.cpp and p_d3d8_state_pack.cpp.
 */
#ifndef P_D3D8_STATE_PRIV_HPP
#define P_D3D8_STATE_PRIV_HPP

#include "p_d3d8_state.hpp"
#include <array>

namespace d3d8 {

inline constexpr uint32_t kRsMax     = 176u;
inline constexpr uint32_t kTssMax    = 32u;
inline constexpr uint32_t kWorldMax  = 256u;
inline constexpr uint32_t kClipMax   = 6u;

struct LightSlot {
    uint32_t            index{};
    uint8_t             defined{};
    uint8_t             enabled{};
    uint16_t            pad{};
    p_d3d8_wire_light_t desc{};
};

struct RsRec {
    uint32_t state;
    uint32_t val;
};

struct TssRec {
    uint32_t stage;
    uint32_t type;
    uint32_t val;
};

struct XformRec {
    uint32_t type;
    float    m[16];
};

struct StateBlock {
    uint32_t                       token{};
    uint32_t                       dev_h{};
    bs_mem::Vec<RsRec>             rs;
    bs_mem::Vec<TssRec>            tss;
    bs_mem::Vec<bs_mem::Unique<XformRec>> xforms;
    bs_mem::Vec<bs_mem::Unique<LightSlot>> lights;
    uint8_t                        has_vp{};
    uint8_t                        has_mat{};
    uint8_t                        has_ib{};
    uint8_t                        clip_mask{};
    uint8_t                        tex_mask{};
    uint8_t                        vb_mask{};
    uint16_t                       pad{};
    p_d3d8_wire_viewport_t         vp{};
    p_d3d8_wire_material_t         mat{};
    float                          clip_planes[kClipMax][4]{};
    uint32_t                       tex_h[kMaxStages]{};
    uint32_t                       vb_h[kMaxStages]{};
    uint32_t                       vb_stride[kMaxStages]{};
    uint32_t                       ib_h{};
    uint32_t                       base_vtx{};
};

struct DeviceState {
    uint32_t               dev_h{};
    uint32_t               recording_sb{};
    uint8_t                vp_set{};
    uint8_t                pad[3]{};
    uint32_t               rs[kRsMax]{};
    uint32_t               tss[kMaxStages][kTssMax]{};
    float                  view[16]{};
    float                  proj[16]{};
    float                  tex_m[kMaxStages][16]{};
    float                  world[kWorldMax][16]{};
    uint32_t               max_world_used{};
    p_d3d8_wire_viewport_t vp{};
    p_d3d8_wire_material_t mat{};
    bs_mem::Vec<bs_mem::Unique<LightSlot>> lights;
    float                  clip_planes[kClipMax][4]{};
    uint32_t               tex_h[kMaxStages]{};
    uint32_t               vb_h[kMaxStages]{};
    uint32_t               vb_stride[kMaxStages]{};
    uint32_t               ib_h{};
    uint32_t               base_vtx{};
};

struct StateMgr::Impl {
    uint32_t                                next_sb = 1u;
    bs_mem::Vec<bs_mem::Unique<DeviceState>> devs;
    bs_mem::Vec<bs_mem::Unique<StateBlock>>  sbs;

    DeviceState *find_or_create(uint32_t dev_h) noexcept;
    DeviceState *find_dev(uint32_t dev_h) noexcept;
    StateBlock  *find_sb(uint32_t dev_h, uint32_t token) noexcept;
};

void init_identity_mat4(float m[16]) noexcept;
void mat4_mul(const float a[16], const float b[16], float out[16]) noexcept;

} // namespace d3d8

#endif /* P_D3D8_STATE_PRIV_HPP */
