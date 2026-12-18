#include "cpu_common.h"

/* 每个阶段通过 CPU 结构体中的暂存值传递数据。请补全以下六个阶段。 */

#define F_NONE 0
#define F_ADD  0
#define F_SUB  1
#define F_AND  2
#define F_XOR  3

static int valid_reg(int r)
{
    return r >= RAX && r <= R14;
}

static int need_regids(int icode)
{
    return icode == I_RRMOVQ || icode == I_IRMOVQ ||
           icode == I_RMMOVQ || icode == I_MRMOVQ ||
           icode == I_ALU || icode == I_PUSHQ ||
           icode == I_POPQ;
}

static int need_valC(int icode)
{
    return icode == I_IRMOVQ || icode == I_RMMOVQ ||
           icode == I_MRMOVQ || icode == I_JMP ||
           icode == I_CALL;
}

void fetch(CPU *cpu)
{
    uint8_t byte0, regbyte;
    uint64_t pos;

    if (cpu->stat != AOK)
        return;

    byte0 = (uint8_t)read_mem(cpu, cpu->pc, 1);
    if (cpu->stat != AOK)
        return;

    cpu->icode = (byte0 >> 4) & 0xF;
    cpu->ifun  = byte0 & 0xF;
    cpu->rA = RNONE;
    cpu->rB = RNONE;
    cpu->valC = 0;

    switch (cpu->icode) {
    case I_HALT:
    case I_NOP:
    case I_IRMOVQ:
    case I_RMMOVQ:
    case I_MRMOVQ:
    case I_CALL:
    case I_RET:
    case I_PUSHQ:
    case I_POPQ:
        if (cpu->ifun != 0) {
            cpu->stat = INS;
            return;
        }
        break;
    case I_RRMOVQ:
    case I_JMP:
        if (cpu->ifun > 6) {
            cpu->stat = INS;
            return;
        }
        break;
    case I_ALU:
        if (cpu->ifun > F_XOR) {
            cpu->stat = INS;
            return;
        }
        break;
    default:
        cpu->stat = INS;
        return;
    }

    if (cpu->icode == I_HALT) {
        cpu->stat = HLT;
        cpu->valP = cpu->pc + 1;
        return;
    }

    pos = cpu->pc + 1;

if (need_regids(cpu->icode)) {
        regbyte = (uint8_t)read_mem(cpu, pos, 1);
        if (cpu->stat != AOK)
            return;
        cpu->rA = (regbyte >> 4) & 0xF;
        cpu->rB = regbyte & 0xF;
        pos++;

        if (cpu->icode == I_IRMOVQ) {
            if (cpu->rA != RNONE || !valid_reg(cpu->rB)) {
                cpu->stat = INS;
                return;
            }
        } else if (cpu->icode == I_PUSHQ || cpu->icode == I_POPQ) {
            if (!valid_reg(cpu->rA) || cpu->rB != RNONE) {
                cpu->stat = INS;
                return;
            }
        } else if (!valid_reg(cpu->rA) || !valid_reg(cpu->rB)) {
            cpu->stat = INS;
            return;
        }
    }

    if (need_valC(cpu->icode)) {
        cpu->valC = read_mem(cpu, pos, 8);
        if (cpu->stat != AOK)
            return;
        pos += 8;
    }

    cpu->valP = pos;
}

void decode(CPU *cpu)
{
    int srcA = RNONE;
    int srcB = RNONE;

    if (cpu->stat != AOK)
        return;

    switch (cpu->icode) {
    case I_RRMOVQ:
    case I_RMMOVQ:
    case I_ALU:
    case I_PUSHQ:
        srcA = cpu->rA;
        break;
    case I_POPQ:
    case I_RET:
        srcA = RSP;
        break;
    default:
        break;
    }

    switch (cpu->icode) {
    case I_RMMOVQ:
    case I_MRMOVQ:
    case I_ALU:
        srcB = cpu->rB;
        break;
    case I_PUSHQ:
    case I_POPQ:
    case I_CALL:
    case I_RET:
        srcB = RSP;
        break;
    default:
        break;
    }

    cpu->valA = (srcA == RNONE) ? 0 : cpu->reg[srcA];
    cpu->valB = (srcB == RNONE) ? 0 : cpu->reg[srcB];
}

void execute(CPU *cpu)
{
    uint64_t a = 0, b = 0, result = 0;
    int set_cc = 0;

    if (cpu->stat != AOK)
        return;

    switch (cpu->icode) {
    case I_RRMOVQ:
        cpu->cnd = check_cond(cpu, cpu->ifun);
        cpu->valE = cpu->valA;
        return;

    case I_IRMOVQ:
        cpu->valE = cpu->valC;
        return;

    case I_RMMOVQ:
    case I_MRMOVQ:    
        a = cpu->valC;
        b = cpu->valB;
        result = b + a;
        break;

    case I_ALU:
        a = cpu->valA;
        b = cpu->valB;
        set_cc = 1;
        switch (cpu->ifun) {
        case F_ADD:
            result = b + a;
            break;
        case F_SUB:
            result = b - a;
            break;
        case F_AND:
            result = b & a;
            break;
        case F_XOR:
            result = b ^ a;
            break;
        default:
            cpu->stat = INS;
            return;
        }
        break;

    case I_JMP:
        cpu->cnd = check_cond(cpu, cpu->ifun);
        return;

    case I_CALL:
    case I_PUSHQ:
        result = cpu->valB - 8;
        break;

    case I_RET:
    case I_POPQ:
        result = cpu->valB + 8;
        break;

    default:
        return;
    }

    cpu->valE = result;

    if (set_cc) {
        cpu->zf = (result == 0);
        cpu->sf = (int)((result >> 63) & 1);

        if (cpu->ifun == F_ADD) {
            cpu->of = (int)((((~(a ^ b)) & (result ^ b)) >> 63) & 1);
        } else if (cpu->ifun == F_SUB) {
            cpu->of = (int)((((b ^ a) & (result ^ b)) >> 63) & 1);
        } else {
            cpu->of = 0;
        }
    }
}

void memory_stage(CPU *cpu)
{
    if (cpu->stat != AOK)
        return;

    switch (cpu->icode) {
    case I_RMMOVQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;

    case I_MRMOVQ:
        cpu->valM = read_mem(cpu, cpu->valE, 8);
        break;

    case I_PUSHQ:
        write_mem(cpu, cpu->valE, 8, cpu->valA);
        break;

    case I_POPQ:
        cpu->valM = read_mem(cpu, cpu->valA, 8);
        break;

    case I_CALL:
        write_mem(cpu, cpu->valE, 8, cpu->valP);
        break;

    case I_RET:
        cpu->valM = read_mem(cpu, cpu->valA, 8);
        break;

    default:
        break;
    }
}

void write_back(CPU *cpu)
{
    switch (cpu->icode) {
    case I_RRMOVQ:
        if (cpu->cnd)
            cpu->reg[cpu->rB] = cpu->valE;
        break;

    case I_IRMOVQ:
        cpu->reg[cpu->rB] = cpu->valE;
        break;

    case I_MRMOVQ:
        cpu->reg[cpu->rA] = cpu->valM;
        break;

    case I_ALU:
        cpu->reg[cpu->rB] = cpu->valE;
        break;

    case I_CALL:
    case I_PUSHQ:
    case I_RET:
    case I_POPQ:
        cpu->reg[RSP] = cpu->valE;

        if (cpu->icode == I_POPQ)
            cpu->reg[cpu->rA] = cpu->valM;

        break;

    default:
        break;
    }
}

void update_pc(CPU *cpu)
{
    if (cpu->stat != AOK)
        return;

    switch (cpu->icode) {
    case I_JMP:
        cpu->pc = cpu->cnd ? cpu->valC : cpu->valP;
        break;
    case I_CALL:
        cpu->pc = cpu->valC;
        break;
    case I_RET:
        cpu->pc = cpu->valM;
        break;
    default:
        cpu->pc = cpu->valP;
        break;
    }
}


