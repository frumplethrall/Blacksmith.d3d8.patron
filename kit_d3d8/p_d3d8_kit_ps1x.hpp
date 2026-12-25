/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_ps1x.hpp
 * Internal shared state and helpers for Direct3D 8 ps_1_1..1_4 ALU and
 * texture-addressing AIR lowering.
 */
#ifndef P_D3D8_KIT_PS1X_HPP
#define P_D3D8_KIT_PS1X_HPP

#include "p_d3d8_kit_mir.hpp"
#include <cstdint>

namespace d3d8::kit {

struct PsInst {
    uint32_t op, dst, src[3];
    bool     coissue;
};

struct PsState {
    Module  &m;
    Builder &b;
    ValueId  ab, fs_u, c_ptr;
    uint32_t ver_minor;
    bool     in_phase2, writes_depth, has_pending;
    ValueId  r[6];
    ValueId  t[6];
    ValueId  v[2];
    ValueId  c_def[8];
    bool     has_def[8];
    ValueId  m3_dot[3];
    uint32_t m3_count;
    ValueId  depth_out;
    ValueId  pending_val;
    uint32_t pending_dst;
};

ValueId ps_read_raw(PsState &s, uint32_t tok) noexcept;
ValueId ps_read_src(PsState &s, uint32_t tok) noexcept;
void    ps_flush_pending(PsState &s) noexcept;
void    ps_write_dst(PsState &s, uint32_t tok, ValueId val, bool defer) noexcept;
ValueId ps_sample_stage(PsState &s, uint32_t stage, ValueId coord, uint32_t tex_kind) noexcept;

bool ps_try_tex_op(PsState &s, const PsInst &in, const FfpKey &tail) noexcept;
int  ps_tex_op_arity(uint32_t op, uint32_t ver_minor, uint8_t &has_dst, uint8_t &num_src) noexcept;

} // namespace d3d8::kit
#endif /* P_D3D8_KIT_PS1X_HPP */
