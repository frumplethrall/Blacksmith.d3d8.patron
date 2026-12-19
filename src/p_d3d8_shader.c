/*
 * d3d8.patron/src/p_d3d8_shader.c
 * Pure-C23 Direct3D 8.1 Vertex Declaration, vs.1.0/1.1 & ps.1.0-1.4 Bytecode
 * Validator, Decoder, and GPU Program Buffer Manager.
 *
 * ZERO runtime MSL generation: validated instructions are encoded into compact
 * uint4 GPU token buffers consumed by the offline AOT AIR interpreter in p_d3d8_ffp.metal.
 * ZERO mutable globals, ZERO raw libc heap/mem/OS primitives, ZERO C++.
 */
#include "p_d3d8_internal.h"

#include <stddef.h>
#include <stdint.h>

#define D3D8_SH_INIT_CAP      32u
#define D3D8_SM1_PARAM_BIT    0x80000000u
#define D3D8_SM1_REG_MASK     0x7FFu
#define D3D8_SM1_END          0x0000FFFFu
#define D3D8_SM1_COMMENT_OP   0xFFFEu
#define D3D8_SM1_PHASE_OP     0xFFFDu

#define D3D8_VP_MAX_TEMPS     12u
#define D3D8_VP_SCRATCH_TEMP  12u
#define D3D8_VP_MAX_INPUTS    16u
#define D3D8_VP_MAX_CONSTS    256u
#define D3D8_PP_MAX_TEMPS     6u
#define D3D8_PP_MAX_CONSTS    8u

/* D3DSIO_* opcodes */
#define SIO_NOP          0u
#define SIO_MOV          1u
#define SIO_ADD          2u
#define SIO_SUB          3u
#define SIO_MAD          4u
#define SIO_MUL          5u
#define SIO_RCP          6u
#define SIO_RSQ          7u
#define SIO_DP3          8u
#define SIO_DP4          9u
#define SIO_MIN          10u
#define SIO_MAX          11u
#define SIO_SLT          12u
#define SIO_SGE          13u
#define SIO_EXP          14u
#define SIO_LOG          15u
#define SIO_LIT          16u
#define SIO_DST          17u
#define SIO_LRP          18u
#define SIO_FRC          19u
#define SIO_M4x4         20u
#define SIO_M4x3         21u
#define SIO_M3x4         22u
#define SIO_M3x3         23u
#define SIO_M3x2         24u
#define SIO_TEXCOORD     64u
#define SIO_TEXKILL      65u
#define SIO_TEX          66u
#define SIO_TEXBEM       67u
#define SIO_TEXBEML      68u
#define SIO_TEXREG2AR    69u
#define SIO_TEXREG2GB    70u
#define SIO_TEXM3x2PAD   71u
#define SIO_TEXM3x2TEX   72u
#define SIO_TEXM3x3PAD   73u
#define SIO_TEXM3x3TEX   74u
#define SIO_TEXM3x3SPEC  76u
#define SIO_TEXM3x3VSPEC 77u
#define SIO_EXPP         78u
#define SIO_LOGP         79u
#define SIO_CND          80u
#define SIO_DEF          81u
#define SIO_TEXREG2RGB   82u
#define SIO_TEXDP3TEX    83u
#define SIO_TEXDP3       85u
#define SIO_TEXM3x3      86u
#define SIO_CMP          88u
#define SIO_BEM          89u

/* Interpreter opcodes matching shaders/p_d3d8_ffp.metal */
enum {
    VP_NOP = 0, VP_MOV, VP_ADD, VP_MAD, VP_MUL, VP_RCP, VP_RSQ, VP_DP3, VP_DP4,
    VP_MIN, VP_MAX, VP_SLT, VP_SGE, VP_EXP, VP_LOG, VP_LIT, VP_DST, VP_FRC,
    VP_EXPP, VP_LOGP, VP_MOVA
};
enum { VP_REG_TEMP = 0, VP_REG_INPUT = 1, VP_REG_CONST = 2, VP_REG_ADDR = 3, VP_REG_OUT = 4 };
enum { VP_OUT_POS = 0, VP_OUT_FOG = 1, VP_OUT_PTS = 2, VP_OUT_COL0 = 3, VP_OUT_TC0 = 5 };

enum {
    PP_NOP = 0, PP_MOV, PP_ADD, PP_MUL, PP_MAD, PP_LRP, PP_DP3, PP_DP4, PP_CND, PP_CMP, PP_BEM,
    PP_TEXLD, PP_TEXCRD, PP_TEXKILL, PP_TEXBEM, PP_TEXBEML, PP_TEXREG2AR, PP_TEXREG2GB,
    PP_TEXREG2RGB, PP_MATROW, PP_MATTEX, PP_MATSPEC, PP_MATVSPEC, PP_MAT3, PP_TEXDP3, PP_TEXDP3TEX
};
enum { PP_REG_TEMP = 0, PP_REG_TEX = 1, PP_REG_COLOR = 2, PP_REG_CONST = 3, PP_REG_TC = 4, PP_REG_NONE = 7 };
enum { PP_MOD_NONE = 0, PP_MOD_NEG, PP_MOD_BIAS, PP_MOD_BIASNEG, PP_MOD_SIGN, PP_MOD_SIGNNEG, PP_MOD_COMP, PP_MOD_X2, PP_MOD_X2NEG };
enum { PP_PROJ_STAGE = 0, PP_PROJ_NONE = 1, PP_PROJ_Z = 2, PP_PROJ_W = 3 };

static uint32_t sm1_reg_type(uint32_t t) {
    return ((t >> 28) & 7u) | ((t >> 8) & 0x18u);
}

static uint32_t sm1_comment_len(uint32_t t) {
    return (t >> 16) & 0x7FFFu;
}

static uint32_t sm1_read_comps(uint8_t swizzle, uint32_t lanes) {
    uint32_t c = 0u;
    for (uint32_t i = 0u; i < 4u; i++) {
        if ((lanes & (1u << i)) != 0u) c |= 1u << ((swizzle >> (2u * i)) & 3u);
    }
    return c;
}

/* ============================================================================
 * Vertex Declaration Decoder (D3DVSD_* tokens)
 * ============================================================================ */
static const uint8_t kVtxFmtBytes[8] = { 4u, 8u, 12u, 16u, 4u, 4u, 4u, 8u };

static int d3d8_decode_vtx_decl(const uint32_t *tokens, uint32_t max_dwords, int is_prog,
                                p_d3d8_vtx_layout_t *out_l, p_d3d8_decl_const_t *out_consts,
                                uint32_t max_consts, uint32_t *out_const_cnt,
                                p_d3d8_tess_outs_t *out_tess) {
    if (!tokens || max_dwords == 0u || !out_l) return 0;
    (void)bs_mem_zero(nullptr, out_l, sizeof(*out_l));
    if (out_const_cnt) *out_const_cnt = 0u;
    if (out_tess) {
        out_tess->normal_in  = -1;
        out_tess->normal_out = -1;
        out_tess->uv_reg     = -1;
    }

    uint32_t stream = 0u, stream_set = 0u;
    uint32_t off[8] = { 0 };
    uint32_t ccnt   = 0u;
    int      ended  = 0;

    for (uint32_t i = 0u; i < max_dwords && i < 4096u; i++) {
        uint32_t t = tokens[i];
        if (t == 0xFFFFFFFFu) { ended = 1; break; }
        uint32_t ttype = (t >> 29) & 7u;
        if (ttype == 1u) { /* STREAM */
            if ((t & (1u << 28)) != 0u) { stream_set = 0u; continue; }
            stream = t & 0xFu;
            if (stream >= P_D3D8_MAX_STREAMS) return 0;
            stream_set = 1u;
            out_l->stream_mask |= (uint16_t)(1u << stream);
        } else if (ttype == 2u) { /* STREAMDATA */
            if (!stream_set) continue;
            if ((t & (1u << 28)) != 0u) {
                off[stream] += 4u * ((t >> 16) & 0xFu);
            } else {
                uint32_t reg = t & 0x1Fu;
                uint32_t dt  = (t >> 16) & 0xFu;
                if (dt > 7u) return 0;
                if (reg < P_D3D8_VTX_NUM_REGS) {
                    out_l->reg[reg].present = 1u;
                    out_l->reg[reg].stream  = (uint8_t)stream;
                    out_l->reg[reg].fmt     = (uint8_t)dt;
                    out_l->reg[reg].offset  = (uint16_t)off[stream];
                }
                off[stream] += kVtxFmtBytes[dt];
            }
            out_l->implied_stride[stream] = off[stream];
        } else if (ttype == 4u) { /* CONSTMEM */
            uint32_t cnt = (t >> 25) & 0xFu;
            uint32_t reg = t & 0x7Fu;
            if (i + 4u * cnt >= max_dwords) return 0;
            for (uint32_t k = 0u; k < cnt; k++) {
                if (out_consts && ccnt < max_consts) {
                    out_consts[ccnt].reg = reg + k;
                    (void)bs_mem_copy(nullptr, out_consts[ccnt].value, 16u,
                                      &tokens[i + 1u + 4u * k], 16u);
                    ccnt++;
                }
            }
            i += 4u * cnt;
        } else if (ttype == 5u) { /* EXT */
            uint32_t cnt = (t >> 24) & 0x1Fu;
            if (i + cnt >= max_dwords) return 0;
            i += cnt;
        } else if (ttype == 3u && out_tess) { /* TESSELLATOR */
            int32_t oreg = (int32_t)(t & 0x1Fu);
            if ((t & 0x10000000u) != 0u) {
                out_tess->uv_reg = oreg;
            } else {
                out_tess->normal_in  = (int32_t)((t >> 20) & 0xFu);
                out_tess->normal_out = oreg;
            }
        }
    }
    if (!ended) return 0;
    if (out_const_cnt) *out_const_cnt = ccnt;
    if (is_prog) {
        for (uint32_t r = 0u; r < P_D3D8_VTX_NUM_REGS; r++) out_l->valid |= out_l->reg[r].present;
    } else {
        out_l->valid = out_l->reg[0].present;
    }
    return out_l->valid ? 1 : 0;
}

/* ============================================================================
 * Pure-C23 vs.1.0 / vs.1.1 Bytecode Validator & GPU Encoder
 * ============================================================================ */
typedef struct d3d8_vs_op_info {
    uint16_t sio;
    uint8_t  vp_op;
    uint8_t  srcs;
    uint8_t  mat_rows;
    uint8_t  mat_dp;
} d3d8_vs_op_info_t;

static const d3d8_vs_op_info_t kVsOps[] = {
    { SIO_MOV,  VP_MOV,  1u, 0u, 0u     }, { SIO_ADD,  VP_ADD,  2u, 0u, 0u     },
    { SIO_SUB,  VP_ADD,  2u, 0u, 0u     }, { SIO_MAD,  VP_MAD,  3u, 0u, 0u     },
    { SIO_MUL,  VP_MUL,  2u, 0u, 0u     }, { SIO_RCP,  VP_RCP,  1u, 0u, 0u     },
    { SIO_RSQ,  VP_RSQ,  1u, 0u, 0u     }, { SIO_DP3,  VP_DP3,  2u, 0u, 0u     },
    { SIO_DP4,  VP_DP4,  2u, 0u, 0u     }, { SIO_MIN,  VP_MIN,  2u, 0u, 0u     },
    { SIO_MAX,  VP_MAX,  2u, 0u, 0u     }, { SIO_SLT,  VP_SLT,  2u, 0u, 0u     },
    { SIO_SGE,  VP_SGE,  2u, 0u, 0u     }, { SIO_EXP,  VP_EXP,  1u, 0u, 0u     },
    { SIO_LOG,  VP_LOG,  1u, 0u, 0u     }, { SIO_LIT,  VP_LIT,  1u, 0u, 0u     },
    { SIO_DST,  VP_DST,  2u, 0u, 0u     }, { SIO_FRC,  VP_FRC,  1u, 0u, 0u     },
    { SIO_EXPP, VP_EXPP, 1u, 0u, 0u     }, { SIO_LOGP, VP_LOGP, 1u, 0u, 0u     },
    { SIO_M4x4, VP_DP4,  2u, 4u, VP_DP4 }, { SIO_M4x3, VP_DP4,  2u, 3u, VP_DP4 },
    { SIO_M3x4, VP_DP3,  2u, 4u, VP_DP3 }, { SIO_M3x3, VP_DP3,  2u, 3u, VP_DP3 },
    { SIO_M3x2, VP_DP3,  2u, 2u, VP_DP3 },
};

typedef struct d3d8_vp_src {
    uint8_t reg, index, swizzle, negate, relative;
} d3d8_vp_src_t;

typedef struct d3d8_vp_ins {
    uint8_t       op, dst_reg, dst_idx, mask;
    d3d8_vp_src_t src[3];
} d3d8_vp_ins_t;

typedef struct d3d8_vs_dec {
    uint32_t       minor;
    uint8_t        temp_wr[D3D8_VP_MAX_TEMPS];
    uint8_t        pos_written;
    uint32_t       ins_cnt;
    uint32_t      *words; /* (1 + ins_cnt) * 4 uint32s */
} d3d8_vs_dec_t;

static const d3d8_vs_op_info_t *vs_find_op(uint32_t op) {
    for (size_t i = 0u; i < sizeof(kVsOps) / sizeof(kVsOps[0]); i++) {
        if (kVsOps[i].sio == op) return &kVsOps[i];
    }
    return nullptr;
}

static uint32_t vs_enc_src(const d3d8_vp_src_t *s) {
    return (uint32_t)s->reg | ((uint32_t)s->index << 4) | ((uint32_t)s->swizzle << 12) |
           ((uint32_t)s->negate << 20) | ((uint32_t)s->relative << 21);
}

static int vs_emit(d3d8_vs_dec_t *d, const d3d8_vp_ins_t *in) {
    if (d->ins_cnt >= P_D3D8_VP_MAX_INSTR) return 0;
    uint32_t *w = d->words + (size_t)(d->ins_cnt + 1u) * 4u;
    w[0] = (uint32_t)in->op | ((uint32_t)in->dst_reg << 8) |
           ((uint32_t)in->dst_idx << 12) | ((uint32_t)(in->mask & 0xFu) << 20);
    w[1] = vs_enc_src(&in->src[0]);
    w[2] = vs_enc_src(&in->src[1]);
    w[3] = vs_enc_src(&in->src[2]);
    d->ins_cnt++;
    return 1;
}

static int vs_decode_dst(d3d8_vs_dec_t *d, uint32_t t, d3d8_vp_ins_t *in) {
    if (((t >> 20) & 0xFu) != 0u) return 0;
    uint32_t rtype = sm1_reg_type(t);
    uint32_t idx   = t & D3D8_SM1_REG_MASK;
    in->mask       = (uint8_t)((t >> 16) & 0xFu);
    if (rtype == 0u) {
        if (idx >= D3D8_VP_MAX_TEMPS) return 0;
        in->dst_reg = VP_REG_TEMP;
    } else if (rtype == 3u) {
        if (idx != 0u) return 0;
        in->dst_reg = VP_REG_ADDR;
    } else if (rtype == 4u) {
        if (idx > 2u) return 0;
        in->dst_reg = VP_REG_OUT;
        idx         = (idx == 0u) ? VP_OUT_POS : (idx == 1u ? VP_OUT_FOG : VP_OUT_PTS);
    } else if (rtype == 5u) {
        if (idx > 1u) return 0;
        in->dst_reg = VP_REG_OUT;
        idx        += VP_OUT_COL0;
    } else if (rtype == 6u) {
        if (idx > 7u) return 0;
        in->dst_reg = VP_REG_OUT;
        idx        += VP_OUT_TC0;
    } else {
        return 0;
    }
    in->dst_idx = (uint8_t)idx;
    if (in->dst_reg == VP_REG_OUT && idx == VP_OUT_POS) d->pos_written = 1u;
    return 1;
}

static int vs_decode_src(uint32_t t, d3d8_vp_src_t *s) {
    uint32_t mod   = (t >> 24) & 0xFu;
    uint32_t rtype = sm1_reg_type(t);
    uint32_t idx   = t & D3D8_SM1_REG_MASK;
    if (mod > 1u) return 0;
    s->negate   = (uint8_t)(mod == 1u);
    s->swizzle  = (uint8_t)((t >> 16) & 0xFFu);
    s->relative = (uint8_t)((t >> 13) & 1u);
    if (rtype == 0u) {
        if (idx >= D3D8_VP_MAX_TEMPS) return 0;
        s->reg = VP_REG_TEMP;
    } else if (rtype == 1u) {
        if (idx >= D3D8_VP_MAX_INPUTS) return 0;
        s->reg = VP_REG_INPUT;
    } else if (rtype == 2u) {
        if (idx >= D3D8_VP_MAX_CONSTS) return 0;
        s->reg = VP_REG_CONST;
    } else {
        return 0;
    }
    if (s->relative && s->reg != VP_REG_CONST) return 0;
    s->index = (uint8_t)idx;
    return 1;
}

static uint32_t vs_lanes_read(uint32_t sio, uint32_t k, uint32_t mask, uint8_t sw, uint32_t mrows) {
    if (mrows) return (k == 0u) ? ((sio == SIO_M4x4 || sio == SIO_M4x3) ? 0xFu : 0x7u) : 0u;
    if (sio == SIO_DP3) return 0x7u;
    if (sio == SIO_DP4) return 0xFu;
    if (sio == SIO_LIT) return 0xBu;
    if (sio == SIO_DST) return (k == 0u) ? 0x6u : 0xAu;
    if (sio == SIO_RCP || sio == SIO_RSQ || sio == SIO_EXP || sio == SIO_LOG ||
        sio == SIO_EXPP || sio == SIO_LOGP) {
        uint32_t l = sw & 3u;
        return (((sw >> 2) & 3u) == l && ((sw >> 4) & 3u) == l && ((sw >> 6) & 3u) == l) ? 1u : 0u;
    }
    return mask;
}

static int vs_check_ports_and_temps(const d3d8_vs_dec_t *d, uint32_t sio, const d3d8_vp_ins_t *in,
                                    uint32_t srcs, uint32_t mrows) {
    uint32_t c_cnt = 0u, v_cnt = 0u;
    for (uint32_t k = 0u; k < srcs; k++) {
        const d3d8_vp_src_t *s = &in->src[k];
        if (d->minor == 0u && s->relative) return 0;
        if (s->reg == VP_REG_CONST) {
            int seen = 0;
            for (uint32_t j = 0u; j < k; j++) {
                seen |= (in->src[j].reg == VP_REG_CONST && in->src[j].index == s->index &&
                         in->src[j].relative == s->relative);
            }
            if (!seen && ++c_cnt > 1u) return 0;
        } else if (s->reg == VP_REG_INPUT) {
            int seen = 0;
            for (uint32_t j = 0u; j < k; j++) {
                seen |= (in->src[j].reg == VP_REG_INPUT && in->src[j].index == s->index);
            }
            if (!seen && ++v_cnt > 1u) return 0;
        } else if (s->reg == VP_REG_TEMP) {
            uint32_t lanes = vs_lanes_read(sio, k, in->mask, s->swizzle, mrows);
            if ((sm1_read_comps(s->swizzle, lanes) & ~(uint32_t)d->temp_wr[s->index]) != 0u) {
                return 0;
            }
        }
    }
    return 1;
}

static int vs_expand_matrix(d3d8_vs_dec_t *d, const d3d8_vp_ins_t *in, uint8_t dp_op, uint32_t rows) {
    int aliased = (in->dst_reg == VP_REG_TEMP &&
                   ((in->src[0].reg == VP_REG_TEMP && in->src[0].index == in->dst_idx) ||
                    (in->src[1].reg == VP_REG_TEMP && in->src[1].index <= in->dst_idx &&
                     (uint32_t)in->src[1].index + rows > in->dst_idx))) ? 1 : 0;
    d3d8_vp_ins_t row = *in;
    row.op            = dp_op;
    if (aliased) { row.dst_reg = VP_REG_TEMP; row.dst_idx = D3D8_VP_SCRATCH_TEMP; }
    for (uint32_t k = 0u; k < rows; k++) {
        if ((in->mask & (1u << k)) == 0u) continue;
        row.mask         = (uint8_t)(1u << k);
        row.src[1]       = in->src[1];
        row.src[1].index = (uint8_t)(in->src[1].index + k);
        if (!vs_emit(d, &row)) return 0;
    }
    if (aliased) {
        d3d8_vp_ins_t mv;
        (void)bs_mem_zero(nullptr, &mv, sizeof(mv));
        mv.op             = VP_MOV;
        mv.dst_reg        = in->dst_reg;
        mv.dst_idx        = in->dst_idx;
        mv.mask           = (uint8_t)(in->mask & ((1u << rows) - 1u));
        mv.src[0].reg     = VP_REG_TEMP;
        mv.src[0].index   = D3D8_VP_SCRATCH_TEMP;
        mv.src[0].swizzle = 0xE4u;
        if (!vs_emit(d, &mv)) return 0;
    }
    return 1;
}

static int vs_decode_ins(d3d8_vs_dec_t *d, uint32_t op, const uint32_t *p, uint32_t cnt) {
    if (op == SIO_NOP) return (cnt == 0u) ? 1 : 0;
    const d3d8_vs_op_info_t *info = vs_find_op(op);
    if (!info || cnt != 1u + info->srcs) return 0;

    d3d8_vp_ins_t in;
    (void)bs_mem_zero(nullptr, &in, sizeof(in));
    in.op = info->vp_op;
    for (uint32_t k = 0u; k < 3u; k++) in.src[k].swizzle = 0xE4u;
    if (!vs_decode_dst(d, p[0], &in)) return 0;
    for (uint32_t k = 0u; k < info->srcs; k++) {
        if (!vs_decode_src(p[1u + k], &in.src[k])) return 0;
    }
    if (d->minor == 0u && in.dst_reg == VP_REG_ADDR) return 0;
    if (!vs_check_ports_and_temps(d, op, &in, info->srcs, info->mat_rows)) return 0;
    if (in.dst_reg == VP_REG_TEMP) d->temp_wr[in.dst_idx] |= in.mask;
    if (op == SIO_SUB) in.src[1].negate ^= 1u;
    if (in.dst_reg == VP_REG_ADDR) {
        if (op != SIO_MOV || info->mat_rows) return 0;
        in.op = VP_MOVA;
    }
    return info->mat_rows ? vs_expand_matrix(d, &in, info->mat_dp, info->mat_rows) : vs_emit(d, &in);
}

static int d3d8_decode_vs(bs_mem_t *hm, const uint32_t *tokens, uint32_t max_dwords,
                          uint32_t **out_words, uint32_t *out_word_cnt) {
    if (!tokens || max_dwords < 2u || (tokens[0] & 0xFFFF0000u) != 0xFFFE0000u) return 0;
    uint32_t maj = (tokens[0] >> 8) & 0xFFu;
    uint32_t min = tokens[0] & 0xFFu;
    if (maj != 1u || min > 1u) return 0;

    uint32_t *words = (uint32_t *)bs_mem_host_calloc(hm, (P_D3D8_VP_MAX_INSTR + 1u) * 4u, sizeof(uint32_t));
    if (!words) return 0;

    d3d8_vs_dec_t d;
    (void)bs_mem_zero(hm, &d, sizeof(d));
    d.minor = min;
    d.words = words;

    uint32_t i = 1u;
    int ended = 0;
    while (i < max_dwords) {
        uint32_t t = tokens[i];
        if (t == D3D8_SM1_END) { ended = 1; break; }
        uint32_t op = t & 0xFFFFu;
        if (op == D3D8_SM1_COMMENT_OP) { i += 1u + sm1_comment_len(t); continue; }
        if ((t & D3D8_SM1_PARAM_BIT) != 0u) { ended = 0; break; }
        uint32_t first = ++i;
        while (i < max_dwords && (tokens[i] & D3D8_SM1_PARAM_BIT) != 0u) i++;
        if (!vs_decode_ins(&d, op, tokens + first, i - first)) { ended = 0; break; }
    }
    if (!ended || !d.pos_written) {
        bs_mem_host_free(hm, words);
        return 0;
    }
    words[0]      = d.ins_cnt;
    *out_words    = words;
    *out_word_cnt = (d.ins_cnt + 1u) * 4u;
    return 1;
}

/* ============================================================================
 * Pure-C23 ps.1.0 - ps.1.4 Bytecode Validator & GPU Encoder
 * ============================================================================ */
typedef struct d3d8_pp_src {
    uint8_t reg, index, swizzle, mod;
} d3d8_pp_src_t;

typedef struct d3d8_pp_ins {
    uint8_t       op, dst_reg, dst_idx, mask;
    int8_t        shift;
    uint8_t       sat, stage, proj, sat_coords;
    d3d8_pp_src_t src[3];
} d3d8_pp_ins_t;

typedef struct d3d8_ps_dec {
    uint32_t             minor;
    uint8_t              v14, max_temps, max_texs, mat_row;
    uint8_t              temp_wr[D3D8_PP_MAX_TEMPS];
    uint8_t              tex_wr;
    uint8_t              has_phase, after_phase;
    uint32_t             texld_dests;
    uint32_t             ins_cnt;
    uint32_t             def_cnt;
    p_d3d8_decl_const_t  defs[D3D8_PP_MAX_CONSTS];
    uint32_t            *words;
} d3d8_ps_dec_t;

static const int8_t kPsShiftLut[16] = {
    0, 1, 2, 3, 127, 127, 127, 127, 127, 127, 127, 127, 127, -3, -2, -1
};
static const uint8_t kPsNegModLut[9] = {
    PP_MOD_NEG, PP_MOD_NONE, PP_MOD_BIASNEG, PP_MOD_BIAS,
    PP_MOD_SIGNNEG, PP_MOD_SIGN, 0xFFu /* comp invalid */, PP_MOD_X2NEG, PP_MOD_X2
};

typedef struct d3d8_ps_arith_info {
    uint16_t sio;
    uint8_t  pp_op;
    uint8_t  srcs;
    uint8_t  min_minor;
} d3d8_ps_arith_info_t;

static const d3d8_ps_arith_info_t kPsArithOps[] = {
    { SIO_MOV, PP_MOV, 1u, 0u }, { SIO_ADD, PP_ADD, 2u, 0u },
    { SIO_SUB, PP_ADD, 2u, 0u }, { SIO_MUL, PP_MUL, 2u, 0u },
    { SIO_MAD, PP_MAD, 3u, 0u }, { SIO_LRP, PP_LRP, 3u, 0u },
    { SIO_DP3, PP_DP3, 2u, 0u }, { SIO_DP4, PP_DP4, 2u, 2u },
    { SIO_CND, PP_CND, 3u, 0u }, { SIO_CMP, PP_CMP, 3u, 2u },
};

static const d3d8_ps_arith_info_t *ps_find_arith(uint32_t op) {
    for (size_t i = 0u; i < sizeof(kPsArithOps) / sizeof(kPsArithOps[0]); i++) {
        if (kPsArithOps[i].sio == op) return &kPsArithOps[i];
    }
    return nullptr;
}

static uint32_t ps_enc_src(const d3d8_pp_src_t *s) {
    return (uint32_t)s->reg | ((uint32_t)(s->index & 0xFu) << 3) |
           ((uint32_t)s->swizzle << 7) | ((uint32_t)s->mod << 15);
}

static int ps_emit(d3d8_ps_dec_t *d, const d3d8_pp_ins_t *in) {
    if (d->ins_cnt >= P_D3D8_PP_MAX_INSTR) return 0;
    uint32_t *w = d->words + (size_t)(d->ins_cnt + 1u) * 4u;
    w[0] = (uint32_t)in->op | ((uint32_t)in->dst_reg << 8) |
           ((uint32_t)(in->dst_idx & 7u) << 11) | ((uint32_t)(in->mask & 0xFu) << 14) |
           ((uint32_t)(in->shift + 4) << 18) | ((uint32_t)in->sat << 21) |
           ((uint32_t)(in->stage & 0xFu) << 22) | ((uint32_t)in->proj << 26) |
           ((uint32_t)in->sat_coords << 28);
    w[1] = ps_enc_src(&in->src[0]);
    w[2] = ps_enc_src(&in->src[1]);
    w[3] = ps_enc_src(&in->src[2]);
    d->ins_cnt++;
    return 1;
}

static void ps_init_ins(d3d8_pp_ins_t *in) {
    (void)bs_mem_zero(nullptr, in, sizeof(*in));
    in->dst_reg = PP_REG_NONE;
    in->mask    = 0xFu;
    for (uint32_t k = 0u; k < 3u; k++) in->src[k].swizzle = 0xE4u;
}

static int ps_reg(const d3d8_ps_dec_t *d, uint32_t rtype, uint32_t idx, uint8_t *out_reg) {
    if (rtype == 0u) { if (idx >= d->max_temps) return 0; *out_reg = PP_REG_TEMP;  return 1; }
    if (rtype == 1u) { if (idx > 1u) return 0;            *out_reg = PP_REG_COLOR; return 1; }
    if (rtype == 2u) { if (idx >= D3D8_PP_MAX_CONSTS) return 0; *out_reg = PP_REG_CONST; return 1; }
    if (rtype == 3u) { if (idx >= d->max_texs) return 0;  *out_reg = d->v14 ? PP_REG_TC : PP_REG_TEX; return 1; }
    return 0;
}

static int ps_dst(const d3d8_ps_dec_t *d, uint32_t t, d3d8_pp_ins_t *in) {
    uint32_t idx = t & D3D8_SM1_REG_MASK;
    if (!ps_reg(d, sm1_reg_type(t), idx, &in->dst_reg)) return 0;
    if (in->dst_reg != PP_REG_TEMP && in->dst_reg != PP_REG_TEX) return 0;
    uint32_t mod = (t >> 20) & 0xFu;
    if ((mod & ~1u) != 0u) return 0;
    int8_t sh = kPsShiftLut[(t >> 24) & 0xFu];
    if (sh == 127) return 0;
    in->dst_idx = (uint8_t)idx;
    in->mask    = (uint8_t)((t >> 16) & 0xFu);
    in->sat     = (uint8_t)(mod & 1u);
    in->shift   = sh;
    return 1;
}

static int ps_src(const d3d8_ps_dec_t *d, uint32_t t, d3d8_pp_src_t *s, uint8_t *out_proj) {
    uint32_t idx = t & D3D8_SM1_REG_MASK;
    if (!ps_reg(d, sm1_reg_type(t), idx, &s->reg)) return 0;
    s->index   = (uint8_t)idx;
    s->swizzle = (uint8_t)((t >> 16) & 0xFFu);
    uint32_t mod = (t >> 24) & 0xFu;
    if (mod == 9u || mod == 10u) {
        if (!out_proj) return 0;
        *out_proj = (mod == 9u) ? PP_PROJ_Z : PP_PROJ_W;
        s->mod    = PP_MOD_NONE;
        return 1;
    }
    if (mod > PP_MOD_X2NEG) return 0;
    s->mod = (uint8_t)mod;
    return 1;
}

static int ps_check_temp(const d3d8_ps_dec_t *d, const d3d8_pp_src_t *s, uint32_t lanes) {
    if (s->reg != PP_REG_TEMP || s->index >= D3D8_PP_MAX_TEMPS) return 1;
    return ((sm1_read_comps(s->swizzle, lanes) & ~(uint32_t)d->temp_wr[s->index]) == 0u) ? 1 : 0;
}

static void ps_mark_wr(d3d8_ps_dec_t *d, const d3d8_pp_ins_t *in) {
    if (in->dst_reg == PP_REG_TEMP && in->dst_idx < D3D8_PP_MAX_TEMPS) d->temp_wr[in->dst_idx] |= in->mask;
    if (in->dst_reg == PP_REG_TEX && in->dst_idx < 8u) d->tex_wr |= (uint8_t)(1u << in->dst_idx);
}

static int ps_arith(d3d8_ps_dec_t *d, uint8_t pp_op, uint32_t srcs, int is_sub,
                    const uint32_t *p, uint32_t cnt) {
    if (cnt != 1u + srcs) return 0;
    d3d8_pp_ins_t in;
    ps_init_ins(&in);
    in.op = pp_op;
    if (!ps_dst(d, p[0], &in)) return 0;
    for (uint32_t k = 0u; k < srcs; k++) {
        if (!ps_src(d, p[1u + k], &in.src[k], nullptr)) return 0;
    }

    static const uint8_t kCP[5] = { 2u, 2u, 2u, 2u, 2u };
    static const uint8_t kTP[5] = { 2u, 2u, 2u, 2u, 3u };
    static const uint8_t kXP[5] = { 1u, 2u, 3u, 3u, 1u };
    static const uint8_t kKP[5] = { 1u, 2u, 2u, 2u, 2u };
    uint8_t cc = 0u, tc = 0u, xc = 0u, kc = 0u;
    for (uint32_t k = 0u; k < srcs; k++) {
        int seen = 0;
        for (uint32_t j = 0u; j < k; j++) {
            seen |= (in.src[j].reg == in.src[k].reg && in.src[j].index == in.src[k].index);
        }
        if (seen) continue;
        if (in.src[k].reg == PP_REG_CONST) cc++;
        else if (in.src[k].reg == PP_REG_TEMP) tc++;
        else if (in.src[k].reg == PP_REG_TEX || in.src[k].reg == PP_REG_TC) xc++;
        else if (in.src[k].reg == PP_REG_COLOR) kc++;
    }
    uint32_t v = (d->minor < 5u) ? d->minor : 4u;
    if (cc > kCP[v] || tc > kTP[v] || xc > kXP[v] || kc > kKP[v]) return 0;

    if (d->minor <= 3u && pp_op == PP_CND &&
        (in.src[0].reg != PP_REG_TEMP || in.src[0].index != 0u || in.src[0].swizzle != 0xFFu)) {
        return 0;
    }
    uint32_t lanes = (pp_op == PP_DP3) ? 0x7u : ((pp_op == PP_DP4) ? 0xFu : in.mask);
    for (uint32_t k = 0u; k < srcs; k++) {
        if (d->minor <= 3u && in.src[k].reg == PP_REG_TEX &&
            ((d->tex_wr >> in.src[k].index) & 1u) == 0u) return 0;
        if (d->v14 && in.src[k].reg == PP_REG_TC) return 0;
        if (d->v14 && d->has_phase && !d->after_phase && in.src[k].reg == PP_REG_COLOR) return 0;
        uint32_t ln = (pp_op == PP_CND && d->minor <= 3u && k == 0u) ? 0x8u : lanes;
        if (!ps_check_temp(d, &in.src[k], ln)) return 0;
    }
    if (is_sub) {
        uint8_t nm = kPsNegModLut[in.src[1].mod];
        if (nm == 0xFFu) return 0;
        in.src[1].mod = nm;
    }
    if (pp_op == PP_BEM) in.stage = in.dst_idx;
    ps_mark_wr(d, &in);
    return ps_emit(d, &in);
}

static int ps_tex_dst(d3d8_ps_dec_t *d, uint32_t t, d3d8_pp_ins_t *in) {
    if (!ps_dst(d, t, in) || in->dst_reg != PP_REG_TEX) return 0;
    in->stage = in->dst_idx;
    if (in->dst_idx < 8u) d->tex_wr |= (uint8_t)(1u << in->dst_idx);
    return 1;
}

static int ps_mat_row(d3d8_ps_dec_t *d, const uint32_t *p, uint32_t cnt, uint32_t row) {
    if (cnt < 2u) return 0;
    d3d8_pp_ins_t in;
    ps_init_ins(&in);
    if (!ps_tex_dst(d, p[0], &in)) return 0;
    in.op       = PP_MATROW;
    in.dst_reg  = PP_REG_NONE;
    in.mask     = 0u;
    in.dst_idx  = (uint8_t)row;
    if (!ps_src(d, p[1], &in.src[0], nullptr)) return 0;
    in.src[1].reg   = PP_REG_TC;
    in.src[1].index = in.stage;
    return ps_emit(d, &in);
}

static int ps_ins14(d3d8_ps_dec_t *d, uint32_t op, const uint32_t *p, uint32_t cnt) {
    d3d8_pp_ins_t in;
    ps_init_ins(&in);
    if (op == SIO_TEX || op == SIO_TEXCOORD) {
        if (cnt != 2u || !ps_dst(d, p[0], &in) || in.dst_reg != PP_REG_TEMP) return 0;
        in.op    = (op == SIO_TEX) ? PP_TEXLD : PP_TEXCRD;
        in.stage = in.dst_idx;
        in.proj  = PP_PROJ_NONE;
        if (!ps_src(d, p[1], &in.src[0], &in.proj)) return 0;
        if (!ps_check_temp(d, &in.src[0], 0x3u)) return 0;
        if (op == SIO_TEX) {
            if ((d->texld_dests & (1u << in.dst_idx)) != 0u) return 0;
            d->texld_dests |= (1u << in.dst_idx);
        }
        ps_mark_wr(d, &in);
        return ps_emit(d, &in);
    }
    if (op == SIO_TEXKILL) {
        if (cnt != 1u) return 0;
        uint32_t idx = p[0] & D3D8_SM1_REG_MASK;
        if (!ps_reg(d, sm1_reg_type(p[0]), idx, &in.src[0].reg)) return 0;
        in.op          = PP_TEXKILL;
        in.src[0].index = (uint8_t)idx;
        if (!ps_check_temp(d, &in.src[0], 0x7u)) return 0;
        return ps_emit(d, &in);
    }
    if (op == SIO_BEM) return ps_arith(d, PP_BEM, 2u, 0, p, cnt);
    return 0;
}

typedef struct d3d8_ps_tex2_map { uint16_t sio; uint8_t pp_op; } d3d8_ps_tex2_map_t;
static const d3d8_ps_tex2_map_t kPsTex2[] = {
    { SIO_TEXBEM,     PP_TEXBEM     }, { SIO_TEXBEML,    PP_TEXBEML    },
    { SIO_TEXREG2AR,  PP_TEXREG2AR  }, { SIO_TEXREG2GB,  PP_TEXREG2GB  },
    { SIO_TEXREG2RGB, PP_TEXREG2RGB }, { SIO_TEXDP3,     PP_TEXDP3     },
    { SIO_TEXDP3TEX,  PP_TEXDP3TEX  },
};

static int ps_ins13(d3d8_ps_dec_t *d, uint32_t op, const uint32_t *p, uint32_t cnt) {
    d3d8_pp_ins_t in;
    ps_init_ins(&in);
    if (op == SIO_TEX || op == SIO_TEXCOORD || op == SIO_TEXKILL) {
        if (cnt != 1u || !ps_tex_dst(d, p[0], &in)) return 0;
        in.src[0].reg   = PP_REG_TC;
        in.src[0].index = in.stage;
        if (op == SIO_TEX)           in.op = PP_TEXLD;
        else if (op == SIO_TEXCOORD) { in.op = PP_TEXCRD; in.proj = PP_PROJ_NONE; in.sat_coords = 1u; }
        else                         { in.op = PP_TEXKILL; in.dst_reg = PP_REG_NONE; }
        return ps_emit(d, &in);
    }
    for (size_t i = 0u; i < sizeof(kPsTex2) / sizeof(kPsTex2[0]); i++) {
        if (kPsTex2[i].sio == op) {
            if (cnt != 2u || !ps_tex_dst(d, p[0], &in) || !ps_src(d, p[1], &in.src[0], nullptr)) return 0;
            in.op = kPsTex2[i].pp_op;
            return ps_emit(d, &in);
        }
    }
    if (op == SIO_TEXM3x2PAD) {
        d->mat_row = 0u;
        if (!ps_mat_row(d, p, cnt, 0u)) return 0;
        d->mat_row = 1u;
        return 1;
    }
    if (op == SIO_TEXM3x3PAD) {
        if (d->mat_row > 1u) d->mat_row = 0u;
        if (!ps_mat_row(d, p, cnt, d->mat_row)) return 0;
        d->mat_row++;
        return 1;
    }
    if (op == SIO_TEXM3x2TEX || op == SIO_TEXM3x3TEX || op == SIO_TEXM3x3 ||
        op == SIO_TEXM3x3SPEC || op == SIO_TEXM3x3VSPEC) {
        uint32_t need_rows = (op == SIO_TEXM3x2TEX) ? 1u : 2u;
        if (d->mat_row != need_rows || !ps_mat_row(d, p, cnt, d->mat_row)) return 0;
        d->mat_row = 0u;
        if (!ps_tex_dst(d, p[0], &in)) return 0;
        in.op = (op == SIO_TEXM3x3) ? PP_MAT3 : (op == SIO_TEXM3x3SPEC ? PP_MATSPEC :
                (op == SIO_TEXM3x3VSPEC ? PP_MATVSPEC : PP_MATTEX));
        if (op == SIO_TEXM3x3SPEC) {
            if (cnt != 3u || !ps_src(d, p[2], &in.src[0], nullptr)) return 0;
        } else if (cnt != 2u) {
            return 0;
        }
        return ps_emit(d, &in);
    }
    return 0;
}

static int ps_decode_def(d3d8_ps_dec_t *d, const uint32_t *p, uint32_t cnt) {
    if (cnt != 5u || sm1_reg_type(p[0]) != 2u) return 0;
    uint32_t idx = p[0] & D3D8_SM1_REG_MASK;
    if (idx >= D3D8_PP_MAX_CONSTS || d->def_cnt >= D3D8_PP_MAX_CONSTS) return 0;
    float vals[4];
    (void)bs_mem_copy(nullptr, vals, sizeof(vals), p + 1, sizeof(vals));
    for (uint32_t k = 0u; k < 4u; k++) {
        vals[k] = (vals[k] < -1.0f) ? -1.0f : ((vals[k] > 1.0f) ? 1.0f : vals[k]);
    }
    d->defs[d->def_cnt].reg = idx;
    (void)bs_mem_copy(nullptr, d->defs[d->def_cnt].value, 16u, vals, 16u);
    d->def_cnt++;
    return 1;
}

static int d3d8_decode_ps(bs_mem_t *hm, const uint32_t *tokens, uint32_t max_dwords,
                          uint32_t **out_words, uint32_t *out_word_cnt,
                          p_d3d8_decl_const_t out_defs[D3D8_PP_MAX_CONSTS],
                          uint32_t *out_def_cnt) {
    if (!tokens || max_dwords < 2u || (tokens[0] & 0xFFFF0000u) != 0xFFFF0000u) return 0;
    uint32_t maj = (tokens[0] >> 8) & 0xFFu;
    uint32_t min = tokens[0] & 0xFFu;
    if (maj != 1u || min > 4u) return 0;

    uint32_t *words = (uint32_t *)bs_mem_host_calloc(hm, (P_D3D8_PP_MAX_INSTR + 1u) * 4u, sizeof(uint32_t));
    if (!words) return 0;

    d3d8_ps_dec_t d;
    (void)bs_mem_zero(hm, &d, sizeof(d));
    d.minor     = min;
    d.v14       = (min == 4u) ? 1u : 0u;
    d.max_temps = d.v14 ? 6u : 2u;
    d.max_texs  = d.v14 ? 6u : 4u;
    d.words     = words;

    for (uint32_t k = 1u; k < max_dwords && tokens[k] != D3D8_SM1_END; k++) {
        uint32_t t = tokens[k];
        if ((t & D3D8_SM1_PARAM_BIT) != 0u) continue;
        uint32_t op = t & 0xFFFFu;
        if (op == D3D8_SM1_COMMENT_OP) { k += sm1_comment_len(t); continue; }
        if (op == D3D8_SM1_PHASE_OP)   d.has_phase = 1u;
        if (op == SIO_DEF)             k += 5u;
    }

    uint32_t i = 1u;
    int ended = 0;
    while (i < max_dwords) {
        uint32_t t = tokens[i];
        if (t == D3D8_SM1_END) { ended = 1; break; }
        uint32_t op = t & 0xFFFFu;
        if (op == D3D8_SM1_COMMENT_OP) { i += 1u + sm1_comment_len(t); continue; }
        if ((t & D3D8_SM1_PARAM_BIT) != 0u) { ended = 0; break; }
        i++;
        if (op == D3D8_SM1_PHASE_OP) {
            if (!d.v14) { ended = 0; break; }
            d.after_phase = 1u;
            d.texld_dests = 0u;
            continue;
        }
        uint32_t first = i;
        if (op == SIO_DEF) {
            i = (first + 5u <= max_dwords) ? (first + 5u) : max_dwords;
        } else {
            while (i < max_dwords && (tokens[i] & D3D8_SM1_PARAM_BIT) != 0u) i++;
        }
        uint32_t cnt = i - first;
        int ok = 0;
        if (op == SIO_NOP) {
            ok = 1;
        } else if (op == SIO_DEF) {
            ok = ps_decode_def(&d, tokens + first, cnt);
        } else {
            const d3d8_ps_arith_info_t *ai = ps_find_arith(op);
            if (ai) {
                ok = (d.minor >= ai->min_minor)
                         ? ps_arith(&d, ai->pp_op, ai->srcs, (op == SIO_SUB), tokens + first, cnt)
                         : 0;
            } else {
                ok = d.v14 ? ps_ins14(&d, op, tokens + first, cnt)
                           : ps_ins13(&d, op, tokens + first, cnt);
            }
        }
        if (!ok) { ended = 0; break; }
    }
    if (!ended || d.temp_wr[0] == 0u) {
        bs_mem_host_free(hm, words);
        return 0;
    }
    words[0]      = d.ins_cnt;
    *out_words    = words;
    *out_word_cnt = (d.ins_cnt + 1u) * 4u;
    if (out_defs && out_def_cnt) {
        (void)bs_mem_copy(hm, out_defs, sizeof(d.defs), d.defs, d.def_cnt * sizeof(d.defs[0]));
        *out_def_cnt = d.def_cnt;
    }
    return 1;
}

/* ============================================================================
 * Opaque Device Shader Manager (VS & PS Handle Pools + GPU Program Buffers)
 * ============================================================================ */
typedef struct d3d8_vs_slot {
    uint8_t              alive;
    uint8_t              is_prog;
    uint16_t             _pad;
    p_d3d8_vtx_layout_t  layout;
    p_d3d8_tess_outs_t   tess;
    p_d3d8_decl_const_t  consts[P_D3D8_MAX_VS_CONSTS];
    uint32_t             const_cnt;
    bs_buf_id            prog_buf;
} d3d8_vs_slot_t;

typedef struct d3d8_ps_slot {
    uint8_t              alive;
    uint8_t              _pad[3];
    p_d3d8_decl_const_t  defs[D3D8_PP_MAX_CONSTS];
    uint32_t             def_cnt;
    bs_buf_id            prog_buf;
} d3d8_ps_slot_t;

struct p_d3d8_shader_mgr {
    p_d3d8_dev_t   *dev;
    bs_lock_t       lock;
    d3d8_vs_slot_t *vs;
    uint32_t        vs_cap;
    d3d8_ps_slot_t *ps;
    uint32_t        ps_cap;
};

p_d3d8_shader_mgr_t *p_d3d8_shader_mgr_create(p_d3d8_dev_t *dev) {
    if (!dev || !dev->ctx) return nullptr;
    bs_mem_t *hm = dev->ctx->host_mem;
    p_d3d8_shader_mgr_t *m = (p_d3d8_shader_mgr_t *)bs_mem_host_calloc(hm, 1u, sizeof(*m));
    if (!m) return nullptr;
    m->dev  = dev;
    m->lock = (bs_lock_t)BS_LOCK_INIT;
    m->vs   = (d3d8_vs_slot_t *)bs_mem_host_calloc(hm, D3D8_SH_INIT_CAP, sizeof(*m->vs));
    m->ps   = (d3d8_ps_slot_t *)bs_mem_host_calloc(hm, D3D8_SH_INIT_CAP, sizeof(*m->ps));
    if (!m->vs || !m->ps) {
        bs_mem_host_free(hm, m->vs);
        bs_mem_host_free(hm, m->ps);
        bs_mem_host_free(hm, m);
        return nullptr;
    }
    m->vs_cap = D3D8_SH_INIT_CAP;
    m->ps_cap = D3D8_SH_INIT_CAP;
    return m;
}

void p_d3d8_shader_mgr_destroy(p_d3d8_shader_mgr_t *m) {
    if (!m || !m->dev || !m->dev->ctx) return;
    p_d3d8_ctx_t *c = m->dev->ctx;
    uint64_t ser    = p_d3d8_retire_serial(c);
    for (uint32_t i = 0u; i < m->vs_cap; i++) {
        if (m->vs[i].alive && BS_BUF_ID_IS_VALID(m->vs[i].prog_buf)) {
            c->res_svc->vt->destroy_buf(c->res_svc->res, m->vs[i].prog_buf, ser);
        }
    }
    for (uint32_t i = 0u; i < m->ps_cap; i++) {
        if (m->ps[i].alive && BS_BUF_ID_IS_VALID(m->ps[i].prog_buf)) {
            c->res_svc->vt->destroy_buf(c->res_svc->res, m->ps[i].prog_buf, ser);
        }
    }
    bs_mem_host_free(c->host_mem, m->vs);
    bs_mem_host_free(c->host_mem, m->ps);
    bs_mem_host_free(c->host_mem, m);
}

uint32_t p_d3d8_svc_vs_create(p_d3d8_dev_t *dev, const uint32_t *decl, uint32_t decl_dwords,
                              const uint32_t *func_or_null, uint32_t func_dwords) {
    if (!dev || !dev->ctx || !dev->shaders || !decl || decl_dwords == 0u) return 0u;
    p_d3d8_ctx_t *c = dev->ctx;
    int is_prog     = (func_or_null != nullptr && func_dwords > 0u) ? 1 : 0;

    p_d3d8_vtx_layout_t layout;
    p_d3d8_tess_outs_t  tess;
    p_d3d8_decl_const_t consts[P_D3D8_MAX_VS_CONSTS];
    uint32_t            ccnt = 0u;
    if (!d3d8_decode_vtx_decl(decl, decl_dwords, is_prog, &layout, consts,
                              P_D3D8_MAX_VS_CONSTS, &ccnt, &tess)) {
        return 0u;
    }

    bs_buf_id pbuf = { 0ull };
    if (is_prog) {
        uint32_t *words = nullptr, wcnt = 0u;
        if (!d3d8_decode_vs(c->host_mem, func_or_null, func_dwords, &words, &wcnt)) {
            bs_nibbler_add_counter(c->nibbler, P_D3D8_NIB_DOMAIN, "vs_decode_reject", 1ull);
            return 0u;
        }
        uint32_t bytes = wcnt * (uint32_t)sizeof(uint32_t);
        pbuf = c->res_svc->vt->create_buf(c->res_svc->res, bytes, words, bytes);
        bs_mem_host_free(c->host_mem, words);
        if (!BS_BUF_ID_IS_VALID(pbuf)) return 0u;
    }

    p_d3d8_shader_mgr_t *m = dev->shaders;
    bs_lock_lock(&m->lock);
    uint32_t h = 0u;
    for (uint32_t i = 0u; i < m->vs_cap; i++) {
        if (!m->vs[i].alive) { h = i + 1u; break; }
    }
    if (h == 0u) {
        uint32_t ncap = m->vs_cap * 2u;
        d3d8_vs_slot_t *nv = (d3d8_vs_slot_t *)bs_mem_host_calloc(c->host_mem, ncap, sizeof(*nv));
        if (!nv) {
            bs_lock_unlock(&m->lock);
            if (BS_BUF_ID_IS_VALID(pbuf)) c->res_svc->vt->destroy_buf(c->res_svc->res, pbuf, p_d3d8_retire_serial(c));
            return 0u;
        }
        (void)bs_mem_copy(c->host_mem, nv, (size_t)ncap * sizeof(*nv),
                          m->vs, (size_t)m->vs_cap * sizeof(*nv));
        bs_mem_host_free(c->host_mem, m->vs);
        h         = m->vs_cap + 1u;
        m->vs     = nv;
        m->vs_cap = ncap;
    }
    d3d8_vs_slot_t *s = &m->vs[h - 1u];
    (void)bs_mem_zero(c->host_mem, s, sizeof(*s));
    s->alive     = 1u;
    s->is_prog   = (uint8_t)is_prog;
    s->layout    = layout;
    s->tess      = tess;
    s->const_cnt = ccnt;
    if (ccnt > 0u) {
        (void)bs_mem_copy(c->host_mem, s->consts, sizeof(s->consts), consts, ccnt * sizeof(consts[0]));
    }
    s->prog_buf  = pbuf;
    bs_lock_unlock(&m->lock);
    return h;
}

void p_d3d8_svc_vs_destroy(p_d3d8_dev_t *dev, uint32_t handle) {
    if (!dev || !dev->ctx || !dev->shaders || handle == 0u) return;
    p_d3d8_shader_mgr_t *m = dev->shaders;
    bs_lock_lock(&m->lock);
    if (handle <= m->vs_cap && m->vs[handle - 1u].alive) {
        d3d8_vs_slot_t *s = &m->vs[handle - 1u];
        if (BS_BUF_ID_IS_VALID(s->prog_buf)) {
            dev->ctx->res_svc->vt->destroy_buf(dev->ctx->res_svc->res, s->prog_buf,
                                               p_d3d8_retire_serial(dev->ctx));
        }
        (void)bs_mem_zero(dev->ctx->host_mem, s, sizeof(*s));
    }
    bs_lock_unlock(&m->lock);
}

uint32_t p_d3d8_svc_ps_create(p_d3d8_dev_t *dev, const uint32_t *func, uint32_t func_dwords) {
    if (!dev || !dev->ctx || !dev->shaders || !func || func_dwords < 2u) return 0u;
    p_d3d8_ctx_t *c = dev->ctx;

    uint32_t            *words = nullptr, wcnt = 0u, dcnt = 0u;
    p_d3d8_decl_const_t  defs[D3D8_PP_MAX_CONSTS];
    if (!d3d8_decode_ps(c->host_mem, func, func_dwords, &words, &wcnt, defs, &dcnt)) {
        bs_nibbler_add_counter(c->nibbler, P_D3D8_NIB_DOMAIN, "ps_decode_reject", 1ull);
        return 0u;
    }
    uint32_t  bytes = wcnt * (uint32_t)sizeof(uint32_t);
    bs_buf_id pbuf  = c->res_svc->vt->create_buf(c->res_svc->res, bytes, words, bytes);
    bs_mem_host_free(c->host_mem, words);
    if (!BS_BUF_ID_IS_VALID(pbuf)) return 0u;

    p_d3d8_shader_mgr_t *m = dev->shaders;
    bs_lock_lock(&m->lock);
    uint32_t h = 0u;
    for (uint32_t i = 0u; i < m->ps_cap; i++) {
        if (!m->ps[i].alive) { h = i + 1u; break; }
    }
    if (h == 0u) {
        uint32_t ncap = m->ps_cap * 2u;
        d3d8_ps_slot_t *np = (d3d8_ps_slot_t *)bs_mem_host_calloc(c->host_mem, ncap, sizeof(*np));
        if (!np) {
            bs_lock_unlock(&m->lock);
            c->res_svc->vt->destroy_buf(c->res_svc->res, pbuf, p_d3d8_retire_serial(c));
            return 0u;
        }
        (void)bs_mem_copy(c->host_mem, np, (size_t)ncap * sizeof(*np),
                          m->ps, (size_t)m->ps_cap * sizeof(*np));
        bs_mem_host_free(c->host_mem, m->ps);
        h         = m->ps_cap + 1u;
        m->ps     = np;
        m->ps_cap = ncap;
    }
    d3d8_ps_slot_t *s = &m->ps[h - 1u];
    (void)bs_mem_zero(c->host_mem, s, sizeof(*s));
    s->alive    = 1u;
    s->def_cnt  = dcnt;
    if (dcnt > 0u) {
        (void)bs_mem_copy(c->host_mem, s->defs, sizeof(s->defs), defs, dcnt * sizeof(defs[0]));
    }
    s->prog_buf = pbuf;
    bs_lock_unlock(&m->lock);
    return h;
}

void p_d3d8_svc_ps_destroy(p_d3d8_dev_t *dev, uint32_t handle) {
    if (!dev || !dev->ctx || !dev->shaders || handle == 0u) return;
    p_d3d8_shader_mgr_t *m = dev->shaders;
    bs_lock_lock(&m->lock);
    if (handle <= m->ps_cap && m->ps[handle - 1u].alive) {
        d3d8_ps_slot_t *s = &m->ps[handle - 1u];
        if (BS_BUF_ID_IS_VALID(s->prog_buf)) {
            dev->ctx->res_svc->vt->destroy_buf(dev->ctx->res_svc->res, s->prog_buf,
                                               p_d3d8_retire_serial(dev->ctx));
        }
        (void)bs_mem_zero(dev->ctx->host_mem, s, sizeof(*s));
    }
    bs_lock_unlock(&m->lock);
}

bs_buf_id p_d3d8_shader_get_vs_buf(const p_d3d8_shader_mgr_t *m, uint32_t h) {
    bs_buf_id inv = { 0ull };
    if (!m || h == 0u || h > m->vs_cap || !m->vs[h - 1u].alive) return inv;
    return m->vs[h - 1u].prog_buf;
}

bs_buf_id p_d3d8_shader_get_ps_buf(const p_d3d8_shader_mgr_t *m, uint32_t h) {
    bs_buf_id inv = { 0ull };
    if (!m || h == 0u || h > m->ps_cap || !m->ps[h - 1u].alive) return inv;
    return m->ps[h - 1u].prog_buf;
}

int p_d3d8_shader_get_vs_layout(const p_d3d8_shader_mgr_t *m, uint32_t h,
                                p_d3d8_vtx_layout_t *out_layout, int *out_is_prog) {
    if (!m || h == 0u || h > m->vs_cap || !m->vs[h - 1u].alive) return 0;
    if (out_layout)  *out_layout  = m->vs[h - 1u].layout;
    if (out_is_prog) *out_is_prog = m->vs[h - 1u].is_prog;
    return 1;
}

uint32_t p_d3d8_shader_get_vs_consts(const p_d3d8_shader_mgr_t *m, uint32_t h,
                                     p_d3d8_decl_const_t *out_consts, uint32_t cap) {
    if (!m || h == 0u || h > m->vs_cap || !m->vs[h - 1u].alive) return 0u;
    uint32_t n = m->vs[h - 1u].const_cnt;
    if (out_consts && cap > 0u) {
        uint32_t c = (n < cap) ? n : cap;
        (void)bs_mem_copy(nullptr, out_consts, c * sizeof(out_consts[0]),
                          m->vs[h - 1u].consts, c * sizeof(out_consts[0]));
    }
    return n;
}

int p_d3d8_shader_get_vs_tess(const p_d3d8_shader_mgr_t *m, uint32_t h,
                              p_d3d8_tess_outs_t *out_tess) {
    if (!m || h == 0u || h > m->vs_cap || !m->vs[h - 1u].alive || !out_tess) return 0;
    *out_tess = m->vs[h - 1u].tess;
    return 1;
}

uint32_t p_d3d8_shader_get_ps_defs(const p_d3d8_shader_mgr_t *m, uint32_t h,
                                   p_d3d8_decl_const_t *out_defs, uint32_t cap) {
    if (!m || h == 0u || h > m->ps_cap || !m->ps[h - 1u].alive) return 0u;
    uint32_t n = m->ps[h - 1u].def_cnt;
    if (out_defs && cap > 0u) {
        uint32_t c = (n < cap) ? n : cap;
        (void)bs_mem_copy(nullptr, out_defs, c * sizeof(out_defs[0]),
                          m->ps[h - 1u].defs, c * sizeof(out_defs[0]));
    }
    return n;
}

void p_d3d8_shader_get_counts(const p_d3d8_shader_mgr_t *m, uint32_t *out_vs, uint32_t *out_ps) {
    uint32_t vc = 0u, pc = 0u;
    if (m) {
        for (uint32_t i = 0u; i < m->vs_cap; i++) {
            if (m->vs[i].alive) vc++;
        }
        for (uint32_t i = 0u; i < m->ps_cap; i++) {
            if (m->ps[i].alive) pc++;
        }
    }
    if (out_vs) *out_vs = vc;
    if (out_ps) *out_ps = pc;
}
