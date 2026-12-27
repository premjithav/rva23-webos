#include "riscv.h"

/* Expand 16-bit RV64C instruction to canonical 32-bit RV64I/F/D instruction.
 * Returns 0 on illegal encoding. */
uint32_t rvc_expand(uint16_t c) {
    uint32_t op = c & 3;
    uint32_t f3 = (c >> 13) & 7;
    uint32_t rd_p = ((c >> 2) & 7) + 8;
    uint32_t rs1_p = ((c >> 7) & 7) + 8;
    uint32_t rs2_p = rd_p;

    if (op == 0) {
        switch (f3) {
            case 0: { /* C.ADDI4SPN */
                uint32_t imm = (((c >> 6) & 1) << 2) | (((c >> 5) & 1) << 3) |
                               (((c >> 11) & 3) << 4) | (((c >> 7) & 0xF) << 6);
                if (imm == 0) return 0;
                return (imm << 20) | (2 << 15) | (0 << 12) | (rd_p << 7) | 0x13;
            }
            case 1: { /* C.FLD */
                uint32_t imm = (((c >> 10) & 7) << 3) | (((c >> 5) & 3) << 6);
                return (imm << 20) | (rs1_p << 15) | (3 << 12) | (rd_p << 7) | 0x07;
            }
            case 2: { /* C.LW */
                uint32_t imm = (((c >> 6) & 1) << 2) | (((c >> 10) & 7) << 3) | (((c >> 5) & 1) << 6);
                return (imm << 20) | (rs1_p << 15) | (2 << 12) | (rd_p << 7) | 0x03;
            }
            case 3: { /* C.LD (RV64) */
                uint32_t imm = (((c >> 10) & 7) << 3) | (((c >> 5) & 3) << 6);
                return (imm << 20) | (rs1_p << 15) | (3 << 12) | (rd_p << 7) | 0x03;
            }
            case 5: { /* C.FSD */
                uint32_t imm = (((c >> 10) & 7) << 3) | (((c >> 5) & 3) << 6);
                return ((imm >> 5) << 25) | (rs2_p << 20) | (rs1_p << 15) | (3 << 12) | ((imm & 0x1F) << 7) | 0x27;
            }
            case 6: { /* C.SW */
                uint32_t imm = (((c >> 6) & 1) << 2) | (((c >> 10) & 7) << 3) | (((c >> 5) & 1) << 6);
                return ((imm >> 5) << 25) | (rs2_p << 20) | (rs1_p << 15) | (2 << 12) | ((imm & 0x1F) << 7) | 0x23;
            }
            case 7: { /* C.SD (RV64) */
                uint32_t imm = (((c >> 10) & 7) << 3) | (((c >> 5) & 3) << 6);
                return ((imm >> 5) << 25) | (rs2_p << 20) | (rs1_p << 15) | (3 << 12) | ((imm & 0x1F) << 7) | 0x23;
            }
            default: return 0;
        }
    }

    if (op == 1) {
        uint32_t rd = (c >> 7) & 0x1F;
        int32_t imm6 = ((c >> 2) & 0x1F) | (((c >> 12) & 1) << 5);
        if (imm6 & 0x20) imm6 |= ~0x3F;
        switch (f3) {
            case 0: /* C.NOP / C.ADDI */
                return (((uint32_t)imm6 & 0xFFF) << 20) | (rd << 15) | (0 << 12) | (rd << 7) | 0x13;
            case 1: /* C.ADDIW (RV64) */
                if (rd == 0) return 0;
                return (((uint32_t)imm6 & 0xFFF) << 20) | (rd << 15) | (0 << 12) | (rd << 7) | 0x1B;
            case 2: /* C.LI */
                return (((uint32_t)imm6 & 0xFFF) << 20) | (0 << 15) | (0 << 12) | (rd << 7) | 0x13;
            case 3: { /* C.ADDI16SP / C.LUI */
                if (rd == 2) {
                    int32_t imm = (((c >> 6) & 1) << 4) | (((c >> 2) & 1) << 5) |
                                  (((c >> 5) & 1) << 6) | (((c >> 3) & 3) << 7) |
                                  (((c >> 12) & 1) << 9);
                    if (imm & 0x200) imm |= ~0x3FF;
                    if (imm == 0) return 0;
                    return (((uint32_t)imm & 0xFFF) << 20) | (2 << 15) | (0 << 12) | (2 << 7) | 0x13;
                } else {
                    int32_t imm = (((c >> 2) & 0x1F) << 12) | (((c >> 12) & 1) << 17);
                    if (imm & 0x20000) imm |= ~0x3FFFF;
                    if (imm == 0) return 0;
                    return ((uint32_t)imm & 0xFFFFF000U) | (rd << 7) | 0x37;
                }
            }
            case 4: {
                uint32_t f2 = (c >> 10) & 3;
                uint32_t sh = ((c >> 2) & 0x1F) | (((c >> 12) & 1) << 5);
                switch (f2) {
                    case 0: /* C.SRLI */
                        return (sh << 20) | (rs1_p << 15) | (5 << 12) | (rs1_p << 7) | 0x13;
                    case 1: /* C.SRAI */
                        return (0x20 << 25) | (sh << 20) | (rs1_p << 15) | (5 << 12) | (rs1_p << 7) | 0x13;
                    case 2: /* C.ANDI */
                        return (((uint32_t)imm6 & 0xFFF) << 20) | (rs1_p << 15) | (7 << 12) | (rs1_p << 7) | 0x13;
                    case 3: {
                        uint32_t f2b = (c >> 5) & 3;
                        if (((c >> 12) & 1) == 0) {
                            switch (f2b) {
                                case 0: return (0x20 << 25) | (rs2_p << 20) | (rs1_p << 15) | (0 << 12) | (rs1_p << 7) | 0x33; /* C.SUB */
                                case 1: return (0x00 << 25) | (rs2_p << 20) | (rs1_p << 15) | (4 << 12) | (rs1_p << 7) | 0x33; /* C.XOR */
                                case 2: return (0x00 << 25) | (rs2_p << 20) | (rs1_p << 15) | (6 << 12) | (rs1_p << 7) | 0x33; /* C.OR */
                                case 3: return (0x00 << 25) | (rs2_p << 20) | (rs1_p << 15) | (7 << 12) | (rs1_p << 7) | 0x33; /* C.AND */
                            }
                        } else {
                            switch (f2b) {
                                case 0: return (0x20 << 25) | (rs2_p << 20) | (rs1_p << 15) | (0 << 12) | (rs1_p << 7) | 0x3B; /* C.SUBW */
                                case 1: return (0x00 << 25) | (rs2_p << 20) | (rs1_p << 15) | (0 << 12) | (rs1_p << 7) | 0x3B; /* C.ADDW */
                                default: return 0;
                            }
                        }
                    }
                }
                return 0;
            }
            case 5: { /* C.J */
                int32_t imm = (((c >> 3) & 7) << 1) | (((c >> 11) & 1) << 4) |
                              (((c >> 2) & 1) << 5) | (((c >> 7) & 1) << 6) |
                              (((c >> 6) & 1) << 7) | (((c >> 9) & 3) << 8) |
                              (((c >> 8) & 1) << 10) | (((c >> 12) & 1) << 11);
                if (imm & 0x800) imm |= ~0xFFF;
                uint32_t u = (uint32_t)imm;
                return (((u >> 20) & 1) << 31) | (((u >> 1) & 0x3FF) << 21) |
                       (((u >> 11) & 1) << 20) | (((u >> 12) & 0xFF) << 12) | (0 << 7) | 0x6F;
            }
            case 6: /* C.BEQZ */
            case 7: { /* C.BNEZ */
                int32_t imm = (((c >> 3) & 3) << 1) | (((c >> 10) & 3) << 3) |
                              (((c >> 2) & 1) << 5) | (((c >> 5) & 3) << 6) |
                              (((c >> 12) & 1) << 8);
                if (imm & 0x100) imm |= ~0x1FF;
                uint32_t u = (uint32_t)imm;
                uint32_t bf3 = (f3 == 6) ? 0 : 1;
                return (((u >> 12) & 1) << 31) | (((u >> 5) & 0x3F) << 25) | (0 << 20) |
                       (rs1_p << 15) | (bf3 << 12) | (((u >> 1) & 0xF) << 8) | (((u >> 11) & 1) << 7) | 0x63;
            }
        }
        return 0;
    }

    if (op == 2) {
        uint32_t rd = (c >> 7) & 0x1F;
        uint32_t rs2 = (c >> 2) & 0x1F;
        uint32_t sh = ((c >> 2) & 0x1F) | (((c >> 12) & 1) << 5);
        switch (f3) {
            case 0: /* C.SLLI */
                return (sh << 20) | (rd << 15) | (1 << 12) | (rd << 7) | 0x13;
            case 1: { /* C.FLDSP */
                uint32_t imm = (((c >> 5) & 3) << 3) | (((c >> 12) & 1) << 5) | (((c >> 2) & 7) << 6);
                return (imm << 20) | (2 << 15) | (3 << 12) | (rd << 7) | 0x07;
            }
            case 2: { /* C.LWSP */
                if (rd == 0) return 0;
                uint32_t imm = (((c >> 4) & 7) << 2) | (((c >> 12) & 1) << 5) | (((c >> 2) & 3) << 6);
                return (imm << 20) | (2 << 15) | (2 << 12) | (rd << 7) | 0x03;
            }
            case 3: { /* C.LDSP (RV64) */
                if (rd == 0) return 0;
                uint32_t imm = (((c >> 5) & 3) << 3) | (((c >> 12) & 1) << 5) | (((c >> 2) & 7) << 6);
                return (imm << 20) | (2 << 15) | (3 << 12) | (rd << 7) | 0x03;
            }
            case 4: {
                if (((c >> 12) & 1) == 0) {
                    if (rs2 == 0) { /* C.JR */
                        if (rd == 0) return 0;
                        return (rd << 15) | 0x67;
                    } else { /* C.MV */
                        return (rs2 << 20) | (0 << 15) | (0 << 12) | (rd << 7) | 0x33;
                    }
                } else {
                    if (rd == 0 && rs2 == 0) return 0x00100073U; /* C.EBREAK */
                    if (rs2 == 0) return (rd << 15) | (1 << 7) | 0x67; /* C.JALR */
                    return (rs2 << 20) | (rd << 15) | (0 << 12) | (rd << 7) | 0x33; /* C.ADD */
                }
            }
            case 5: { /* C.FSDSP */
                uint32_t imm = (((c >> 10) & 7) << 3) | (((c >> 7) & 7) << 6);
                return ((imm >> 5) << 25) | (rs2 << 20) | (2 << 15) | (3 << 12) | ((imm & 0x1F) << 7) | 0x27;
            }
            case 6: { /* C.SWSP */
                uint32_t imm = (((c >> 9) & 0xF) << 2) | (((c >> 7) & 3) << 6);
                return ((imm >> 5) << 25) | (rs2 << 20) | (2 << 15) | (2 << 12) | ((imm & 0x1F) << 7) | 0x23;
            }
            case 7: { /* C.SDSP (RV64) */
                uint32_t imm = (((c >> 10) & 7) << 3) | (((c >> 7) & 7) << 6);
                return ((imm >> 5) << 25) | (rs2 << 20) | (2 << 15) | (3 << 12) | ((imm & 0x1F) << 7) | 0x23;
            }
        }
    }
    return 0;
}
