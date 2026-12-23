#include "riscv.h"
#include <math.h>
#include <string.h>

static inline uint64_t box_f32(float f) {
    uint32_t u;
    memcpy(&u, &f, 4);
    return 0xFFFFFFFF00000000ULL | (uint64_t)u;
}
static inline float unbox_f32(uint64_t v) {
    uint32_t u = ((v >> 32) == 0xFFFFFFFFU) ? (uint32_t)v : 0x7FC00000U;
    float f;
    memcpy(&f, &u, 4);
    return f;
}
static inline uint64_t box_f64(double d) {
    uint64_t u;
    memcpy(&u, &d, 8);
    return u;
}
static inline double unbox_f64(uint64_t v) {
    double d;
    memcpy(&d, &v, 8);
    return d;
}
static inline void mark_fs_dirty(Cpu *c) {
    c->mstatus = (c->mstatus & ~MSTATUS_FS) | MSTATUS_FS;
}

static uint32_t fclass_f32(float x) {
    uint32_t u; memcpy(&u, &x, 4);
    uint32_t sign = u >> 31, exp = (u >> 23) & 0xFF, frac = u & 0x7FFFFF;
    if (exp == 0xFF) {
        if (frac == 0) return sign ? (1u << 0) : (1u << 7);
        return (frac & 0x400000) ? (1u << 9) : (1u << 8);
    }
    if (exp == 0) {
        if (frac == 0) return sign ? (1u << 3) : (1u << 4);
        return sign ? (1u << 2) : (1u << 5);
    }
    return sign ? (1u << 1) : (1u << 6);
}

static uint32_t fclass_f64(double x) {
    uint64_t u; memcpy(&u, &x, 8);
    uint64_t sign = u >> 63, exp = (u >> 52) & 0x7FF, frac = u & ((1ULL << 52) - 1);
    if (exp == 0x7FF) {
        if (frac == 0) return sign ? (1u << 0) : (1u << 7);
        return (frac & (1ULL << 51)) ? (1u << 9) : (1u << 8);
    }
    if (exp == 0) {
        if (frac == 0) return sign ? (1u << 3) : (1u << 4);
        return sign ? (1u << 2) : (1u << 5);
    }
    return sign ? (1u << 1) : (1u << 6);
}

bool fpu_exec(Machine *m, uint32_t w) {
    Cpu *c = &m->cpu;
    if ((c->mstatus & MSTATUS_FS) == 0) {
        cpu_raise_trap(c, CAUSE_ILLEGAL_INSN, w);
        return false;
    }
    uint32_t op = w & 0x7F;
    uint32_t rd = (w >> 7) & 0x1F;
    uint32_t f3 = (w >> 12) & 7;
    uint32_t rs1 = (w >> 15) & 0x1F;
    uint32_t rs2 = (w >> 20) & 0x1F;
    uint32_t rs3 = (w >> 27) & 0x1F;
    uint32_t f7 = (w >> 25) & 0x7F;

    if (op == 0x07) { /* FLW / FLD */
        int64_t imm = (int32_t)w >> 20;
        uint64_t va = c->x[rs1] + (uint64_t)imm;
        uint64_t val = 0;
        if (f3 == 2) {
            if (!mem_read(m, va, 4, &val)) return false;
            c->f[rd] = 0xFFFFFFFF00000000ULL | (uint32_t)val;
        } else if (f3 == 3) {
            if (!mem_read(m, va, 8, &val)) return false;
            c->f[rd] = val;
        } else { cpu_raise_trap(c, CAUSE_ILLEGAL_INSN, w); return false; }
        mark_fs_dirty(c);
        return true;
    }
    if (op == 0x27) { /* FSW / FSD */
        int32_t imm = ((int32_t)(w & 0xFE000000U) >> 20) | (int32_t)((w >> 7) & 0x1F);
        uint64_t va = c->x[rs1] + (uint64_t)(int64_t)imm;
        if (f3 == 2) return mem_write(m, va, 4, (uint32_t)c->f[rs2]);
        if (f3 == 3) return mem_write(m, va, 8, c->f[rs2]);
        cpu_raise_trap(c, CAUSE_ILLEGAL_INSN, w);
        return false;
    }

    if (op == 0x43 || op == 0x47 || op == 0x4B || op == 0x4F) {
        uint32_t fmt = (w >> 25) & 3;
        if (fmt == 0) {
            float a = unbox_f32(c->f[rs1]), b = unbox_f32(c->f[rs2]), d = unbox_f32(c->f[rs3]);
            float r = 0;
            if (op == 0x43) r = fmaf(a, b, d);
            else if (op == 0x47) r = fmaf(a, b, -d);
            else if (op == 0x4B) r = fmaf(-a, b, d);
            else r = fmaf(-a, b, -d);
            c->f[rd] = box_f32(r);
            mark_fs_dirty(c);
            return true;
        } else if (fmt == 1) {
            double a = unbox_f64(c->f[rs1]), b = unbox_f64(c->f[rs2]), d = unbox_f64(c->f[rs3]);
            double r = 0;
            if (op == 0x43) r = fma(a, b, d);
            else if (op == 0x47) r = fma(a, b, -d);
            else if (op == 0x4B) r = fma(-a, b, d);
            else r = fma(-a, b, -d);
            c->f[rd] = box_f64(r);
            mark_fs_dirty(c);
            return true;
        }
        cpu_raise_trap(c, CAUSE_ILLEGAL_INSN, w);
        return false;
    }

    /* OP-FP (0x53) */
    switch (f7) {
        case 0x00: c->f[rd] = box_f32(unbox_f32(c->f[rs1]) + unbox_f32(c->f[rs2])); mark_fs_dirty(c); return true;
        case 0x01: c->f[rd] = box_f64(unbox_f64(c->f[rs1]) + unbox_f64(c->f[rs2])); mark_fs_dirty(c); return true;
        case 0x04: c->f[rd] = box_f32(unbox_f32(c->f[rs1]) - unbox_f32(c->f[rs2])); mark_fs_dirty(c); return true;
        case 0x05: c->f[rd] = box_f64(unbox_f64(c->f[rs1]) - unbox_f64(c->f[rs2])); mark_fs_dirty(c); return true;
        case 0x08: c->f[rd] = box_f32(unbox_f32(c->f[rs1]) * unbox_f32(c->f[rs2])); mark_fs_dirty(c); return true;
        case 0x09: c->f[rd] = box_f64(unbox_f64(c->f[rs1]) * unbox_f64(c->f[rs2])); mark_fs_dirty(c); return true;
        case 0x0C: c->f[rd] = box_f32(unbox_f32(c->f[rs1]) / unbox_f32(c->f[rs2])); mark_fs_dirty(c); return true;
        case 0x0D: c->f[rd] = box_f64(unbox_f64(c->f[rs1]) / unbox_f64(c->f[rs2])); mark_fs_dirty(c); return true;
        case 0x2C: c->f[rd] = box_f32(sqrtf(unbox_f32(c->f[rs1]))); mark_fs_dirty(c); return true;
        case 0x2D: c->f[rd] = box_f64(sqrt(unbox_f64(c->f[rs1]))); mark_fs_dirty(c); return true;

        case 0x10: { /* FSGNJ.S / FSGNJN.S / FSGNJX.S */
            uint32_t a = (uint32_t)c->f[rs1], b = (uint32_t)c->f[rs2];
            uint32_t s = (f3 == 0) ? (b & 0x80000000U) : (f3 == 1) ? (~b & 0x80000000U) : ((a ^ b) & 0x80000000U);
            c->f[rd] = 0xFFFFFFFF00000000ULL | (a & 0x7FFFFFFFU) | s;
            mark_fs_dirty(c);
            return true;
        }
        case 0x11: { /* FSGNJ.D / FSGNJN.D / FSGNJX.D */
            uint64_t a = c->f[rs1], b = c->f[rs2];
            uint64_t s = (f3 == 0) ? (b & (1ULL << 63)) : (f3 == 1) ? (~b & (1ULL << 63)) : ((a ^ b) & (1ULL << 63));
            c->f[rd] = (a & ~(1ULL << 63)) | s;
            mark_fs_dirty(c);
            return true;
        }
        case 0x14: { /* FMIN.S / FMAX.S */
            float a = unbox_f32(c->f[rs1]), b = unbox_f32(c->f[rs2]);
            float r = isnan(a) ? b : isnan(b) ? a : (f3 == 0) ? fminf(a, b) : fmaxf(a, b);
            c->f[rd] = box_f32(r); mark_fs_dirty(c); return true;
        }
        case 0x15: { /* FMIN.D / FMAX.D */
            double a = unbox_f64(c->f[rs1]), b = unbox_f64(c->f[rs2]);
            double r = isnan(a) ? b : isnan(b) ? a : (f3 == 0) ? fmin(a, b) : fmax(a, b);
            c->f[rd] = box_f64(r); mark_fs_dirty(c); return true;
        }
        case 0x20: /* FCVT.S.D */
            c->f[rd] = box_f32((float)unbox_f64(c->f[rs1])); mark_fs_dirty(c); return true;
        case 0x21: /* FCVT.D.S */
            c->f[rd] = box_f64((double)unbox_f32(c->f[rs1])); mark_fs_dirty(c); return true;

        case 0x50: { /* FEQ.S / FLT.S / FLE.S */
            float a = unbox_f32(c->f[rs1]), b = unbox_f32(c->f[rs2]);
            uint64_t r = (f3 == 2) ? (a == b) : (f3 == 1) ? (a < b) : (a <= b);
            if (rd) c->x[rd] = r;
            return true;
        }
        case 0x51: { /* FEQ.D / FLT.D / FLE.D */
            double a = unbox_f64(c->f[rs1]), b = unbox_f64(c->f[rs2]);
            uint64_t r = (f3 == 2) ? (a == b) : (f3 == 1) ? (a < b) : (a <= b);
            if (rd) c->x[rd] = r;
            return true;
        }
        case 0x60: { /* FCVT.{W,WU,L,LU}.S */
            float a = unbox_f32(c->f[rs1]);
            uint64_t r = 0;
            if (rs2 == 0) r = (uint64_t)(int64_t)(int32_t)a;
            else if (rs2 == 1) r = (uint64_t)(int64_t)(int32_t)(uint32_t)a;
            else if (rs2 == 2) r = (uint64_t)(int64_t)a;
            else if (rs2 == 3) r = (uint64_t)a;
            if (rd) c->x[rd] = r;
            return true;
        }
        case 0x61: { /* FCVT.{W,WU,L,LU}.D */
            double a = unbox_f64(c->f[rs1]);
            uint64_t r = 0;
            if (rs2 == 0) r = (uint64_t)(int64_t)(int32_t)a;
            else if (rs2 == 1) r = (uint64_t)(int64_t)(int32_t)(uint32_t)a;
            else if (rs2 == 2) r = (uint64_t)(int64_t)a;
            else if (rs2 == 3) r = (uint64_t)a;
            if (rd) c->x[rd] = r;
            return true;
        }
        case 0x68: { /* FCVT.S.{W,WU,L,LU} */
            uint64_t a = c->x[rs1];
            float r = (rs2 == 0) ? (float)(int32_t)a : (rs2 == 1) ? (float)(uint32_t)a : (rs2 == 2) ? (float)(int64_t)a : (float)a;
            c->f[rd] = box_f32(r); mark_fs_dirty(c); return true;
        }
        case 0x69: { /* FCVT.D.{W,WU,L,LU} */
            uint64_t a = c->x[rs1];
            double r = (rs2 == 0) ? (double)(int32_t)a : (rs2 == 1) ? (double)(uint32_t)a : (rs2 == 2) ? (double)(int64_t)a : (double)a;
            c->f[rd] = box_f64(r); mark_fs_dirty(c); return true;
        }
        case 0x70: /* FMV.X.W / FCLASS.S */
            if (rd) c->x[rd] = (f3 == 0) ? (uint64_t)(int64_t)(int32_t)c->f[rs1] : fclass_f32(unbox_f32(c->f[rs1]));
            return true;
        case 0x71: /* FMV.X.D / FCLASS.D */
            if (rd) c->x[rd] = (f3 == 0) ? c->f[rs1] : fclass_f64(unbox_f64(c->f[rs1]));
            return true;
        case 0x78: /* FMV.W.X */
            c->f[rd] = 0xFFFFFFFF00000000ULL | (uint32_t)c->x[rs1]; mark_fs_dirty(c); return true;
        case 0x79: /* FMV.D.X */
            c->f[rd] = c->x[rs1]; mark_fs_dirty(c); return true;
    }
    cpu_raise_trap(c, CAUSE_ILLEGAL_INSN, w);
    return false;
}
