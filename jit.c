/*
 * JIT.C - Just-In-Time Compiler to Native x86-64 Machine Code
 *
 * This is the crown jewel of the project. When a loop becomes "hot" (executed
 * 100+ times), the JIT compiles it to native x86-64 instructions that execute directly
 * on the CPU without interpretation overhead.
 *
 * The JIT manually encodes machine code bytes:
 *   - REX prefixes for 64-bit operations (0x48)
 *   - ModR/M bytes for operand encoding
 *   - Actual x86-64 instruction opcodes
 *
 * Result: 10-100x speedup for hot loops!
 */

#include "jit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

/* === Executable Memory Management === */

// Allocate executable memory (special permissions required to run code from heap)
static void jit_buffer_init(JITBuffer* buffer, int size) {
    buffer->capacity = size;
    buffer->offset = 0;

#ifdef _WIN32
    // Windows: Use VirtualAlloc with PAGE_EXECUTE_READWRITE
    buffer->code = VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!buffer->code) {
        fprintf(stderr, "VirtualAlloc failed\n");
        exit(1);
    }
#else
    // Unix/Linux: Use mmap with PROT_EXEC
    buffer->code = mmap(NULL, size, PROT_READ | PROT_WRITE | PROT_EXEC,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (buffer->code == MAP_FAILED) {
        perror("mmap failed");
        exit(1);
    }
#endif
}

static void jit_buffer_free(JITBuffer* buffer) {
#ifdef _WIN32
    VirtualFree(buffer->code, 0, MEM_RELEASE);
#else
    munmap(buffer->code, buffer->capacity);
#endif
}

static void emit_jit_byte(JITBuffer* buffer, uint8_t byte) {
    if (buffer->offset >= buffer->capacity) {
        fprintf(stderr, "JIT buffer overflow\n");
        exit(1);
    }
    buffer->code[buffer->offset++] = byte;
}

static void emit_jit_int32(JITBuffer* buffer, int32_t value) {
    emit_jit_byte(buffer, value & 0xFF);
    emit_jit_byte(buffer, (value >> 8) & 0xFF);
    emit_jit_byte(buffer, (value >> 16) & 0xFF);
    emit_jit_byte(buffer, (value >> 24) & 0xFF);
}

static void emit_jit_int64(JITBuffer* buffer, int64_t value) {
    for (int i = 0; i < 8; i++) {
        emit_jit_byte(buffer, (value >> (i * 8)) & 0xFF);
    }
}

/* === x86-64 Instruction Encoding Helpers === */
// These functions manually encode x86-64 machine code instructions

// Emit REX.W prefix for 64-bit operations (REX = 0100WRXB)
static void emit_rex_w(JITBuffer* buffer, int r, int b) {
    uint8_t rex = 0x48;  // REX.W bit set (64-bit operand size)
    if (r & 8) rex |= 0x04;  // REX.R (extends ModR/M reg field)
    if (b & 8) rex |= 0x01;  // REX.B (extends ModR/M r/m field)
    emit_jit_byte(buffer, rex);
}

// Emit ModR/M byte: [mod:2 bits][reg:3 bits][r/m:3 bits]
static void emit_modrm(JITBuffer* buffer, int mod, int reg, int rm) {
    emit_jit_byte(buffer, (mod << 6) | ((reg & 7) << 3) | (rm & 7));
}

// Emit SIB byte: [scale:2 bits][index:3 bits][base:3 bits]
static void emit_sib(JITBuffer* buffer, int scale, int index, int base) {
    emit_jit_byte(buffer, (scale << 6) | ((index & 7) << 3) | (base & 7));
}

// Emit REX.W prefix with all extension bits
static void emit_rex_w_full(JITBuffer* buffer, int r, int x, int b) {
    uint8_t rex = 0x48;
    if (r & 8) rex |= 0x04;  // REX.R
    if (x & 8) rex |= 0x02;  // REX.X (extends SIB index)
    if (b & 8) rex |= 0x01;  // REX.B
    emit_jit_byte(buffer, rex);
}

// Load from [base + index*8]: mov reg, [base + index*8]
// Note: R13 as base requires mod=01 with disp8=0 due to x86-64 encoding quirk
static void emit_mov_reg_mem_sib(JITBuffer* buffer, X64Register reg, X64Register base, X64Register index) {
    emit_rex_w_full(buffer, reg, index, base);
    emit_jit_byte(buffer, 0x8B);
    // R13 (base & 7 == 5) with mod=00 is interpreted as [disp32 + index*scale]
    // Must use mod=01 with disp8=0 when base is R13 or RBP
    if ((base & 7) == 5) {
        emit_modrm(buffer, 0b01, reg, 0b100);  // mod=01, r/m=100 indicates SIB follows
        emit_sib(buffer, 3, index, base);      // scale=3 means *8
        emit_jit_byte(buffer, 0);              // disp8=0
    } else {
        emit_modrm(buffer, 0b00, reg, 0b100);  // mod=00, r/m=100 indicates SIB follows
        emit_sib(buffer, 3, index, base);      // scale=3 means *8
    }
}

// Store to [base + index*8]: mov [base + index*8], reg
// Note: R13 as base requires mod=01 with disp8=0 due to x86-64 encoding quirk
static void emit_mov_mem_sib_reg(JITBuffer* buffer, X64Register base, X64Register index, X64Register reg) {
    emit_rex_w_full(buffer, reg, index, base);
    emit_jit_byte(buffer, 0x89);
    // R13 (base & 7 == 5) with mod=00 is interpreted as [disp32 + index*scale]
    // Must use mod=01 with disp8=0 when base is R13 or RBP
    if ((base & 7) == 5) {
        emit_modrm(buffer, 0b01, reg, 0b100);  // mod=01, r/m=100 indicates SIB follows
        emit_sib(buffer, 3, index, base);      // scale=3 means *8
        emit_jit_byte(buffer, 0);              // disp8=0
    } else {
        emit_modrm(buffer, 0b00, reg, 0b100);  // mod=00, r/m=100 indicates SIB follows
        emit_sib(buffer, 3, index, base);      // scale=3 means *8
    }
}

// Stack operations: push/pop

// Emit: push reg (0x50 + register number)
static void emit_push(JITBuffer* buffer, X64Register reg) {
    if (reg >= R8) {
        emit_jit_byte(buffer, 0x41);  // REX.B for extended registers
    }
    emit_jit_byte(buffer, 0x50 + (reg & 7));
}

// Emit: pop reg (0x58 + register number)
static void emit_pop(JITBuffer* buffer, X64Register reg) {
    if (reg >= R8) {
        emit_jit_byte(buffer, 0x41);  // REX.B
    }
    emit_jit_byte(buffer, 0x58 + (reg & 7));
}

static void emit_mov_reg_imm64(JITBuffer* buffer, X64Register reg, int64_t value) {
    emit_rex_w(buffer, 0, reg);
    emit_jit_byte(buffer, 0xB8 + (reg & 7));
    emit_jit_int64(buffer, value);
}

static void emit_mov_reg_reg(JITBuffer* buffer, X64Register dest, X64Register src) {
    emit_rex_w(buffer, src, dest);
    emit_jit_byte(buffer, 0x89);
    emit_modrm(buffer, 0b11, src, dest);
}

static void emit_add_reg_reg(JITBuffer* buffer, X64Register dest, X64Register src) {
    emit_rex_w(buffer, src, dest);
    emit_jit_byte(buffer, 0x01);
    emit_modrm(buffer, 0b11, src, dest);
}

static void emit_sub_reg_reg(JITBuffer* buffer, X64Register dest, X64Register src) {
    emit_rex_w(buffer, src, dest);
    emit_jit_byte(buffer, 0x29);
    emit_modrm(buffer, 0b11, src, dest);
}

static void emit_imul_reg_reg(JITBuffer* buffer, X64Register dest, X64Register src) {
    emit_rex_w(buffer, dest, src);
    emit_jit_byte(buffer, 0x0F);
    emit_jit_byte(buffer, 0xAF);
    emit_modrm(buffer, 0b11, dest, src);
}

static void emit_neg(JITBuffer* buffer, X64Register reg) {
    emit_rex_w(buffer, 0, reg);
    emit_jit_byte(buffer, 0xF7);
    emit_modrm(buffer, 0b11, 3, reg);
}

static void emit_cqo(JITBuffer* buffer) {
    emit_rex_w(buffer, 0, 0);
    emit_jit_byte(buffer, 0x99);
}

static void emit_idiv(JITBuffer* buffer, X64Register divisor) {
    emit_rex_w(buffer, 0, divisor);
    emit_jit_byte(buffer, 0xF7);
    emit_modrm(buffer, 0b11, 7, divisor);
}

static void emit_cmp_reg_reg(JITBuffer* buffer, X64Register left, X64Register right) {
    emit_rex_w(buffer, right, left);
    emit_jit_byte(buffer, 0x39);
    emit_modrm(buffer, 0b11, right, left);
}

static void emit_setl(JITBuffer* buffer, X64Register reg) {
    if (reg >= R8 || reg >= 4) {
        emit_jit_byte(buffer, 0x40 | (reg >= R8 ? 1 : 0));
    }
    emit_jit_byte(buffer, 0x0F);
    emit_jit_byte(buffer, 0x9C);
    emit_modrm(buffer, 0b11, 0, reg);
}

static void emit_setg(JITBuffer* buffer, X64Register reg) {
    if (reg >= R8 || reg >= 4) {
        emit_jit_byte(buffer, 0x40 | (reg >= R8 ? 1 : 0));
    }
    emit_jit_byte(buffer, 0x0F);
    emit_jit_byte(buffer, 0x9F);
    emit_modrm(buffer, 0b11, 0, reg);
}

static void emit_sete(JITBuffer* buffer, X64Register reg) {
    if (reg >= R8 || reg >= 4) {
        emit_jit_byte(buffer, 0x40 | (reg >= R8 ? 1 : 0));
    }
    emit_jit_byte(buffer, 0x0F);
    emit_jit_byte(buffer, 0x94);
    emit_modrm(buffer, 0b11, 0, reg);
}

static void emit_movzx_reg_reg8(JITBuffer* buffer, X64Register dest, X64Register src) {
    emit_rex_w(buffer, dest, src);
    emit_jit_byte(buffer, 0x0F);
    emit_jit_byte(buffer, 0xB6);
    emit_modrm(buffer, 0b11, dest, src);
}

static void emit_mov_reg_mem(JITBuffer* buffer, X64Register reg, X64Register base, int32_t offset) {
    emit_rex_w(buffer, reg, base);
    emit_jit_byte(buffer, 0x8B);

    if (offset == 0 && (base & 7) != RBP) {
        emit_modrm(buffer, 0b00, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
    } else if (offset >= -128 && offset < 128) {
        emit_modrm(buffer, 0b01, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
        emit_jit_byte(buffer, offset & 0xFF);
    } else {
        emit_modrm(buffer, 0b10, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
        emit_jit_int32(buffer, offset);
    }
}

static void emit_mov_mem_reg(JITBuffer* buffer, X64Register base, int32_t offset, X64Register reg) {
    emit_rex_w(buffer, reg, base);
    emit_jit_byte(buffer, 0x89);

    if (offset == 0 && (base & 7) != RBP) {
        emit_modrm(buffer, 0b00, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
    } else if (offset >= -128 && offset < 128) {
        emit_modrm(buffer, 0b01, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
        emit_jit_byte(buffer, offset & 0xFF);
    } else {
        emit_modrm(buffer, 0b10, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
        emit_jit_int32(buffer, offset);
    }
}

// Load 32-bit value with zero-extension: mov r32, [base + offset]
static void emit_mov_reg32_mem(JITBuffer* buffer, X64Register reg, X64Register base, int32_t offset) {
    // No REX.W prefix = 32-bit operation (zero-extends to 64-bit)
    if (reg >= R8 || base >= R8) {
        uint8_t rex = 0x40;
        if (reg & 8) rex |= 0x04;
        if (base & 8) rex |= 0x01;
        emit_jit_byte(buffer, rex);
    }
    emit_jit_byte(buffer, 0x8B);

    if (offset == 0 && (base & 7) != RBP) {
        emit_modrm(buffer, 0b00, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
    } else if (offset >= -128 && offset < 128) {
        emit_modrm(buffer, 0b01, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
        emit_jit_byte(buffer, offset & 0xFF);
    } else {
        emit_modrm(buffer, 0b10, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
        emit_jit_int32(buffer, offset);
    }
}

// Store 32-bit value: mov [base + offset], r32
static void emit_mov_mem_reg32(JITBuffer* buffer, X64Register base, int32_t offset, X64Register reg) {
    // No REX.W prefix = 32-bit operation
    if (reg >= R8 || base >= R8) {
        uint8_t rex = 0x40;
        if (reg & 8) rex |= 0x04;
        if (base & 8) rex |= 0x01;
        emit_jit_byte(buffer, rex);
    }
    emit_jit_byte(buffer, 0x89);

    if (offset == 0 && (base & 7) != RBP) {
        emit_modrm(buffer, 0b00, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
    } else if (offset >= -128 && offset < 128) {
        emit_modrm(buffer, 0b01, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
        emit_jit_byte(buffer, offset & 0xFF);
    } else {
        emit_modrm(buffer, 0b10, reg, base);
        if ((base & 7) == RSP) emit_jit_byte(buffer, 0x24);
        emit_jit_int32(buffer, offset);
    }
}

static void emit_ret(JITBuffer* buffer) {
    emit_jit_byte(buffer, 0xC3);
}

/* === Assembly Dump === */

// Helper to get register name
static const char* reg_name_64(int reg) {
    static const char* names[] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                                   "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"};
    return names[reg & 15];
}

static const char* reg_name_8(int reg) {
    static const char* names[] = {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil",
                                   "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"};
    return names[reg & 15];
}

// Dump generated x86-64 assembly in human-readable format
static void dump_jit_assembly(uint8_t* code, int start_offset, int end_offset) {
    printf("\n[JIT] Generated x86-64 Assembly:\n");
    printf("----------------------------------------\n");

    int i = start_offset;
    while (i < end_offset) {
        printf("  %04x:  ", i - start_offset);

        // Print raw bytes first (up to 10)
        int instr_start = i;
        uint8_t op = code[i];
        int rex = 0, rex_w = 0, rex_r = 0, rex_x = 0, rex_b = 0;

        // Check for REX prefix (0x40-0x4F)
        if ((op & 0xF0) == 0x40) {
            rex = 1;
            rex_w = (op & 0x08) >> 3;
            rex_r = (op & 0x04) >> 2;
            rex_x = (op & 0x02) >> 1;
            rex_b = (op & 0x01);
            i++;
            op = code[i];
        }

        // Decode instruction
        char instr[128] = "";
        int bytes_consumed = 1;

        // push r64 (0x50-0x57)
        if ((op & 0xF8) == 0x50) {
            int reg = (op & 7) | (rex_b << 3);
            snprintf(instr, sizeof(instr), "push %s", reg_name_64(reg));
        }
        // pop r64 (0x58-0x5F)
        else if ((op & 0xF8) == 0x58) {
            int reg = (op & 7) | (rex_b << 3);
            snprintf(instr, sizeof(instr), "pop %s", reg_name_64(reg));
        }
        // ret (0xC3)
        else if (op == 0xC3) {
            snprintf(instr, sizeof(instr), "ret");
        }
        // mov r64, imm64 (0xB8-0xBF with REX.W)
        else if ((op & 0xF8) == 0xB8 && rex_w) {
            int reg = (op & 7) | (rex_b << 3);
            int64_t imm = *(int64_t*)&code[i + 1];
            snprintf(instr, sizeof(instr), "mov %s, 0x%llx", reg_name_64(reg), (long long)imm);
            bytes_consumed = 9;
        }
        // mov r/m64, r64 (0x89)
        else if (op == 0x89) {
            uint8_t modrm = code[i + 1];
            int mod = (modrm >> 6) & 3;
            int reg = ((modrm >> 3) & 7) | (rex_r << 3);
            int rm = (modrm & 7) | (rex_b << 3);
            bytes_consumed = 2;

            if (mod == 3) {
                snprintf(instr, sizeof(instr), "mov %s, %s", reg_name_64(rm), reg_name_64(reg));
            } else if (mod == 0 && (modrm & 7) == 4) {
                // SIB follows
                uint8_t sib = code[i + 2];
                int scale = 1 << ((sib >> 6) & 3);
                int idx = ((sib >> 3) & 7) | (rex_x << 3);
                int base = (sib & 7) | (rex_b << 3);
                bytes_consumed = 3;
                snprintf(instr, sizeof(instr), "mov [%s + %s*%d], %s",
                        reg_name_64(base), reg_name_64(idx), scale, reg_name_64(reg));
            } else if (mod == 1 && (modrm & 7) == 4) {
                uint8_t sib = code[i + 2];
                int scale = 1 << ((sib >> 6) & 3);
                int idx = ((sib >> 3) & 7) | (rex_x << 3);
                int base = (sib & 7) | (rex_b << 3);
                int8_t disp = code[i + 3];
                bytes_consumed = 4;
                if (disp == 0)
                    snprintf(instr, sizeof(instr), "mov [%s + %s*%d], %s",
                            reg_name_64(base), reg_name_64(idx), scale, reg_name_64(reg));
                else
                    snprintf(instr, sizeof(instr), "mov [%s + %s*%d + %d], %s",
                            reg_name_64(base), reg_name_64(idx), scale, disp, reg_name_64(reg));
            } else if (mod == 1) {
                int8_t disp = code[i + 2];
                bytes_consumed = 3;
                snprintf(instr, sizeof(instr), "mov [%s + %d], %s", reg_name_64(rm), disp, reg_name_64(reg));
            } else {
                snprintf(instr, sizeof(instr), "mov [...], %s", reg_name_64(reg));
            }
        }
        // mov r64, r/m64 (0x8B)
        else if (op == 0x8B) {
            uint8_t modrm = code[i + 1];
            int mod = (modrm >> 6) & 3;
            int reg = ((modrm >> 3) & 7) | (rex_r << 3);
            int rm = (modrm & 7) | (rex_b << 3);
            bytes_consumed = 2;

            if (mod == 3) {
                snprintf(instr, sizeof(instr), "mov %s, %s", reg_name_64(reg), reg_name_64(rm));
            } else if (mod == 0 && (modrm & 7) == 4) {
                uint8_t sib = code[i + 2];
                int scale = 1 << ((sib >> 6) & 3);
                int idx = ((sib >> 3) & 7) | (rex_x << 3);
                int base = (sib & 7) | (rex_b << 3);
                bytes_consumed = 3;
                snprintf(instr, sizeof(instr), "mov %s, [%s + %s*%d]",
                        reg_name_64(reg), reg_name_64(base), reg_name_64(idx), scale);
            } else if (mod == 1 && (modrm & 7) == 4) {
                uint8_t sib = code[i + 2];
                int scale = 1 << ((sib >> 6) & 3);
                int idx = ((sib >> 3) & 7) | (rex_x << 3);
                int base = (sib & 7) | (rex_b << 3);
                int8_t disp = code[i + 3];
                bytes_consumed = 4;
                if (disp == 0)
                    snprintf(instr, sizeof(instr), "mov %s, [%s + %s*%d]",
                            reg_name_64(reg), reg_name_64(base), reg_name_64(idx), scale);
                else
                    snprintf(instr, sizeof(instr), "mov %s, [%s + %s*%d + %d]",
                            reg_name_64(reg), reg_name_64(base), reg_name_64(idx), scale, disp);
            } else if (mod == 1) {
                int8_t disp = code[i + 2];
                bytes_consumed = 3;
                snprintf(instr, sizeof(instr), "mov %s, [%s + %d]", reg_name_64(reg), reg_name_64(rm), disp);
            } else {
                snprintf(instr, sizeof(instr), "mov %s, [...]", reg_name_64(reg));
            }
        }
        // add r/m64, r64 (0x01)
        else if (op == 0x01) {
            uint8_t modrm = code[i + 1];
            int reg = ((modrm >> 3) & 7) | (rex_r << 3);
            int rm = (modrm & 7) | (rex_b << 3);
            bytes_consumed = 2;
            snprintf(instr, sizeof(instr), "add %s, %s", reg_name_64(rm), reg_name_64(reg));
        }
        // sub r/m64, r64 (0x29)
        else if (op == 0x29) {
            uint8_t modrm = code[i + 1];
            int reg = ((modrm >> 3) & 7) | (rex_r << 3);
            int rm = (modrm & 7) | (rex_b << 3);
            bytes_consumed = 2;
            snprintf(instr, sizeof(instr), "sub %s, %s", reg_name_64(rm), reg_name_64(reg));
        }
        // cmp r/m64, r64 (0x39)
        else if (op == 0x39) {
            uint8_t modrm = code[i + 1];
            int reg = ((modrm >> 3) & 7) | (rex_r << 3);
            int rm = (modrm & 7) | (rex_b << 3);
            bytes_consumed = 2;
            snprintf(instr, sizeof(instr), "cmp %s, %s", reg_name_64(rm), reg_name_64(reg));
        }
        // test r/m64, r64 (0x85)
        else if (op == 0x85) {
            uint8_t modrm = code[i + 1];
            int reg = ((modrm >> 3) & 7) | (rex_r << 3);
            int rm = (modrm & 7) | (rex_b << 3);
            bytes_consumed = 2;
            snprintf(instr, sizeof(instr), "test %s, %s", reg_name_64(rm), reg_name_64(reg));
        }
        // xor r/m64, r64 (0x31)
        else if (op == 0x31) {
            uint8_t modrm = code[i + 1];
            int reg = ((modrm >> 3) & 7) | (rex_r << 3);
            int rm = (modrm & 7) | (rex_b << 3);
            bytes_consumed = 2;
            snprintf(instr, sizeof(instr), "xor %s, %s", reg_name_64(rm), reg_name_64(reg));
        }
        // inc/dec r/m64 (0xFF)
        else if (op == 0xFF) {
            uint8_t modrm = code[i + 1];
            int op_ext = (modrm >> 3) & 7;
            int rm = (modrm & 7) | (rex_b << 3);
            bytes_consumed = 2;
            if (op_ext == 0)
                snprintf(instr, sizeof(instr), "inc %s", reg_name_64(rm));
            else if (op_ext == 1)
                snprintf(instr, sizeof(instr), "dec %s", reg_name_64(rm));
            else
                snprintf(instr, sizeof(instr), "??? /%d", op_ext);
        }
        // jmp rel32 (0xE9)
        else if (op == 0xE9) {
            int32_t rel = *(int32_t*)&code[i + 1];
            bytes_consumed = 5;
            snprintf(instr, sizeof(instr), "jmp 0x%04x", (i - start_offset) + 5 + rel);
        }
        // Two-byte opcodes (0x0F xx)
        else if (op == 0x0F) {
            uint8_t op2 = code[i + 1];
            bytes_consumed = 2;

            // imul r64, r/m64 (0x0F AF)
            if (op2 == 0xAF) {
                uint8_t modrm = code[i + 2];
                int reg = ((modrm >> 3) & 7) | (rex_r << 3);
                int rm = (modrm & 7) | (rex_b << 3);
                bytes_consumed = 3;
                snprintf(instr, sizeof(instr), "imul %s, %s", reg_name_64(reg), reg_name_64(rm));
            }
            // movzx r64, r/m8 (0x0F B6)
            else if (op2 == 0xB6) {
                uint8_t modrm = code[i + 2];
                int reg = ((modrm >> 3) & 7) | (rex_r << 3);
                int rm = (modrm & 7) | (rex_b << 3);
                bytes_consumed = 3;
                snprintf(instr, sizeof(instr), "movzx %s, %s", reg_name_64(reg), reg_name_8(rm));
            }
            // setl (0x0F 9C)
            else if (op2 == 0x9C) {
                uint8_t modrm = code[i + 2];
                int rm = (modrm & 7) | (rex_b << 3);
                bytes_consumed = 3;
                snprintf(instr, sizeof(instr), "setl %s", reg_name_8(rm));
            }
            // setg (0x0F 9F)
            else if (op2 == 0x9F) {
                uint8_t modrm = code[i + 2];
                int rm = (modrm & 7) | (rex_b << 3);
                bytes_consumed = 3;
                snprintf(instr, sizeof(instr), "setg %s", reg_name_8(rm));
            }
            // sete (0x0F 94)
            else if (op2 == 0x94) {
                uint8_t modrm = code[i + 2];
                int rm = (modrm & 7) | (rex_b << 3);
                bytes_consumed = 3;
                snprintf(instr, sizeof(instr), "sete %s", reg_name_8(rm));
            }
            // setz (0x0F 94) - same as sete
            // jz rel32 (0x0F 84)
            else if (op2 == 0x84) {
                int32_t rel = *(int32_t*)&code[i + 2];
                bytes_consumed = 6;
                snprintf(instr, sizeof(instr), "jz 0x%04x", (i - start_offset) + 6 + rel);
            }
            // jnz rel32 (0x0F 85)
            else if (op2 == 0x85) {
                int32_t rel = *(int32_t*)&code[i + 2];
                bytes_consumed = 6;
                snprintf(instr, sizeof(instr), "jnz 0x%04x", (i - start_offset) + 6 + rel);
            }
            else {
                snprintf(instr, sizeof(instr), "0F %02X ...", op2);
            }
        }
        else {
            snprintf(instr, sizeof(instr), "db 0x%02x", op);
        }

        // Print hex bytes
        int total_bytes = (i - instr_start) + bytes_consumed;
        for (int j = instr_start; j < instr_start + total_bytes && j < end_offset; j++) {
            printf("%02x ", code[j]);
        }
        // Pad to align assembly column
        for (int j = total_bytes; j < 10; j++) {
            printf("   ");
        }
        printf(" %s\n", instr);

        i = instr_start + total_bytes;
    }
    printf("----------------------------------------\n");
}

void jit_init(JITCompiler* jit) {
    jit_buffer_init(&jit->buffer, 1024 * 1024);
    jit->function_count = 0;
}

void jit_free(JITCompiler* jit) {
    jit_buffer_free(&jit->buffer);
}

/* === JIT Compilation Core === */

// Compile a bytecode loop to native x86-64 code
// Now compiles the ENTIRE loop including condition, body, and jumps
JITFunction_t jit_compile_loop(JITCompiler* jit, uint8_t* bytecode, int start, int end) {
    JITBuffer* buf = &jit->buffer;
    void* function_start = buf->code + buf->offset;
    int prologue_start = buf->offset;

    // Track bytecode offset -> native code offset for jump patching
    int* bc_to_native = calloc(end + 16, sizeof(int));

    // Track jumps that need patching (bytecode offset, native offset of jump displacement)
    int jump_patches[64][2];  // [bytecode_target, native_offset_of_disp32]
    int jump_patch_count = 0;

    // Track where loop exit jumps go (for OP_JMP_IF_FALSE when condition is false)
    int exit_patches[32];
    int exit_patch_count = 0;

    // Function prologue: set up stack frame and save callee-saved registers
    // Windows x64 calling convention: RCX=locals, RDX=stack, R8=stack_top pointer
    emit_push(buf, RBP);
    emit_mov_reg_reg(buf, RBP, RSP);
    emit_push(buf, RBX);   // Save callee-saved registers
    emit_push(buf, R12);
    emit_push(buf, R13);
    emit_push(buf, R14);

    // Register allocation for compiled code
    // R12 = locals array pointer
    // R13 = stack array pointer
    // R14 = stack_top pointer address
    // RBX = current stack_top value
    emit_mov_reg_reg(buf, R12, RCX);
    emit_mov_reg_reg(buf, R13, RDX);
    emit_mov_reg_reg(buf, R14, R8);

    // Load initial stack_top value (32-bit int)
    emit_mov_reg32_mem(buf, RBX, R14, 0);

    // Compile bytecode to x86-64
    int ip = start;
    // Translate each bytecode instruction to x86-64
    while (ip <= end) {
        // Record native offset for this bytecode offset
        bc_to_native[ip] = buf->offset;

        uint8_t op = bytecode[ip++];

        switch (op) {
            case OP_PUSH: {
                int64_t value = *(int64_t*)(&bytecode[ip]);
                ip += 8;

                // mov rax, immediate
                emit_mov_reg_imm64(buf, RAX, value);
                // mov [r13 + rbx*8], rax   (stack[stack_top] = value)
                emit_mov_mem_sib_reg(buf, R13, RBX, RAX);
                // inc rbx   (stack_top++)
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_POP: {
                // stack_top--
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                break;
            }

            case OP_LOAD_LOCAL: {
                uint8_t local_idx = bytecode[ip++];
                // Load locals[local_idx] into RAX
                emit_mov_reg_mem(buf, RAX, R12, local_idx * 8);
                // Push onto stack
                emit_mov_mem_sib_reg(buf, R13, RBX, RAX);
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_STORE_LOCAL: {
                uint8_t local_idx = bytecode[ip++];
                // Pop from stack into RAX
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RAX, R13, RBX);
                // Store into locals[local_idx]
                emit_mov_mem_reg(buf, R12, local_idx * 8, RAX);
                break;
            }

            case OP_ADD: {
                // Pop b, pop a, push a+b
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RCX, R13, RBX);

                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RAX, R13, RBX);

                emit_add_reg_reg(buf, RAX, RCX);

                emit_mov_mem_sib_reg(buf, R13, RBX, RAX);
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_SUB: {
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RCX, R13, RBX);

                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RAX, R13, RBX);

                emit_sub_reg_reg(buf, RAX, RCX);

                emit_mov_mem_sib_reg(buf, R13, RBX, RAX);
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_MUL: {
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RCX, R13, RBX);

                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RAX, R13, RBX);

                emit_imul_reg_reg(buf, RAX, RCX);

                emit_mov_mem_sib_reg(buf, R13, RBX, RAX);
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_GT: {
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RCX, R13, RBX);

                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RAX, R13, RBX);

                emit_cmp_reg_reg(buf, RAX, RCX);
                emit_setg(buf, RAX);
                emit_movzx_reg_reg8(buf, RAX, RAX);

                emit_mov_mem_sib_reg(buf, R13, RBX, RAX);
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_LT: {
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RCX, R13, RBX);

                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RAX, R13, RBX);

                emit_cmp_reg_reg(buf, RAX, RCX);
                emit_setl(buf, RAX);
                emit_movzx_reg_reg8(buf, RAX, RAX);

                emit_mov_mem_sib_reg(buf, R13, RBX, RAX);
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_EQ: {
                // Pop b, pop a, push (a == b)
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RCX, R13, RBX);

                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RAX, R13, RBX);

                emit_cmp_reg_reg(buf, RAX, RCX);
                emit_sete(buf, RAX);
                emit_movzx_reg_reg8(buf, RAX, RAX);

                emit_mov_mem_sib_reg(buf, R13, RBX, RAX);
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_NOT: {
                // Pop, invert, push
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RBX);
                emit_mov_reg_mem_sib(buf, RAX, R13, RBX);

                // test rax, rax; setz al; movzx rax, al
                emit_rex_w(buf, RAX, RAX);
                emit_jit_byte(buf, 0x85);
                emit_modrm(buf, 0b11, RAX, RAX);

                emit_jit_byte(buf, 0x0F);
                emit_jit_byte(buf, 0x94);
                emit_modrm(buf, 0b11, 0, RAX);

                emit_movzx_reg_reg8(buf, RAX, RAX);

                emit_mov_mem_sib_reg(buf, R13, RBX, RAX);
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_DUP: {
                // Duplicate top of stack
                emit_mov_reg_reg(buf, RAX, RBX);
                emit_rex_w(buf, 0, RAX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RAX);
                emit_mov_reg_mem_sib(buf, RCX, R13, RAX);
                emit_mov_mem_sib_reg(buf, R13, RBX, RCX);
                emit_rex_w(buf, 0, RBX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 0, RBX);
                break;
            }

            case OP_JMP: {
                int32_t offset = *(int32_t*)(&bytecode[ip]);
                ip += 4;
                int target = ip + offset;

                // Check if this is a backward jump (loop back)
                if (target >= start && target <= end) {
                    // jmp rel32 - will patch later
                    emit_jit_byte(buf, 0xE9);
                    jump_patches[jump_patch_count][0] = target;
                    jump_patches[jump_patch_count][1] = buf->offset;
                    jump_patch_count++;
                    emit_jit_int32(buf, 0);  // placeholder
                } else {
                    // Jump outside loop - exit
                    emit_jit_byte(buf, 0xE9);
                    exit_patches[exit_patch_count++] = buf->offset;
                    emit_jit_int32(buf, 0);  // placeholder, will patch to epilogue
                }
                break;
            }

            case OP_JMP_IF_FALSE: {
                int32_t offset = *(int32_t*)(&bytecode[ip]);
                ip += 4;
                int target = ip + offset;

                // Peek at top of stack (don't pop - compiler emits separate OP_POP)
                // mov rax, [r13 + (rbx-1)*8]
                emit_mov_reg_reg(buf, RAX, RBX);
                emit_rex_w(buf, 0, RAX);
                emit_jit_byte(buf, 0xFF);
                emit_modrm(buf, 0b11, 1, RAX);  // dec rax
                emit_mov_reg_mem_sib(buf, RAX, R13, RAX);

                // test rax, rax
                emit_rex_w(buf, RAX, RAX);
                emit_jit_byte(buf, 0x85);
                emit_modrm(buf, 0b11, RAX, RAX);

                // If zero (false), jump to target (usually loop exit)
                if (target > end) {
                    // Jump outside loop - exit
                    // jz rel32
                    emit_jit_byte(buf, 0x0F);
                    emit_jit_byte(buf, 0x84);
                    exit_patches[exit_patch_count++] = buf->offset;
                    emit_jit_int32(buf, 0);  // placeholder
                } else {
                    // Jump within loop
                    emit_jit_byte(buf, 0x0F);
                    emit_jit_byte(buf, 0x84);
                    jump_patches[jump_patch_count][0] = target;
                    jump_patches[jump_patch_count][1] = buf->offset;
                    jump_patch_count++;
                    emit_jit_int32(buf, 0);  // placeholder
                }
                break;
            }

            case OP_HALT:
                goto done_compiling;

            default:
                // Unsupported opcode - bail out
                goto done_compiling;
        }
    }

done_compiling:
    // Record end position for any remaining bytecode offsets
    bc_to_native[ip] = buf->offset;

    // Epilogue label - this is where exit jumps go
    int epilogue_offset = buf->offset;

    // Function epilogue: clean up and return
    // Store final stack_top value back to memory (32-bit int)
    emit_mov_mem_reg32(buf, R14, 0, RBX);

    // Return 0 (xor rax, rax)
    emit_rex_w(buf, 0, RAX);
    emit_jit_byte(buf, 0x31);
    emit_modrm(buf, 0b11, RAX, RAX);

    // Restore callee-saved registers
    emit_pop(buf, R14);
    emit_pop(buf, R13);
    emit_pop(buf, R12);
    emit_pop(buf, RBX);
    emit_pop(buf, RBP);
    emit_ret(buf);

    // Patch all internal jumps
    for (int i = 0; i < jump_patch_count; i++) {
        int target_bc = jump_patches[i][0];
        int patch_offset = jump_patches[i][1];
        int target_native = bc_to_native[target_bc];
        int32_t rel = target_native - (patch_offset + 4);
        *(int32_t*)(buf->code + patch_offset) = rel;
    }

    // Patch all exit jumps to go to epilogue
    for (int i = 0; i < exit_patch_count; i++) {
        int patch_offset = exit_patches[i];
        int32_t rel = epilogue_offset - (patch_offset + 4);
        *(int32_t*)(buf->code + patch_offset) = rel;
    }

    free(bc_to_native);

    // Cast the executable memory to a function pointer and return it
    // The CPU will now execute this memory as native code!
    return (JITFunction_t)function_start;
}

/* === VM with JIT Compilation === */

// Enhanced VM that profiles and JIT-compiles hot loops
void vm_run_with_jit(VM* vm, JITCompiler* jit) {
    bool* is_compiled = calloc(MAX_CODE, sizeof(bool));
    JITFunction_t* compiled_functions = calloc(MAX_CODE, sizeof(JITFunction_t));

    while (1) {
        int current_ip = vm->ip;

        // Check if at a loop header and profile it
        for (int i = 0; i < vm->loop_header_count; i++) {
            if (current_ip == vm->loop_headers[i]) {
                vm->execution_counts[current_ip]++;

                // Hot loop detected! Time to JIT compile
                if (vm->execution_counts[current_ip] >= JIT_THRESHOLD &&
                    !is_compiled[current_ip]) {

                    printf("[JIT] Compiling hot loop at offset %d (executed %d times)\n",
                           current_ip, vm->execution_counts[current_ip]);

                    // Find ALL backward jumps that return to loop header
                    // For nested loops, need the LAST backward jump (outermost loop)
                    // This marks the end of the entire loop body
                    int scan = current_ip;
                    int end = current_ip;
                    int loop_exit = -1;

                    while (scan < MAX_CODE) {
                        uint8_t op = vm->code[scan];
                        if (op == OP_JMP) {
                            int32_t offset = *(int32_t*)(&vm->code[scan + 1]);
                            int target = scan + 5 + offset;
                            if (target == current_ip) {
                                // Found a backward jump to loop header
                                // For inner loops, just use this one (stop at first match)
                                end = scan + 4;  // Include the jump instruction
                                break;  // Stop at first backward jump
                            }
                            scan += 5;
                        } else if (op == OP_JMP_IF_FALSE) {
                            int32_t offset = *(int32_t*)(&vm->code[scan + 1]);
                            loop_exit = scan + 5 + offset;  // Where to go after loop
                            scan += 5;
                        } else if (op == OP_PUSH) {
                            scan += 9;
                        } else if (op == OP_LOAD_LOCAL || op == OP_STORE_LOCAL) {
                            scan += 2;
                        } else if (op == OP_HALT) {
                            break;
                        } else {
                            scan += 1;
                        }
                    }

                    int code_start = jit->buffer.offset;
                    JITFunction_t compiled = jit_compile_loop(jit, vm->code, current_ip, end);
                    int code_end = jit->buffer.offset;
                    compiled_functions[current_ip] = compiled;
                    is_compiled[current_ip] = true;

                    printf("[JIT] Compilation complete! (bytecode %d-%d)\n", current_ip, end);

                    // Dump the generated assembly
                    dump_jit_assembly(jit->buffer.code, code_start, code_end);
                }

                // Use the compiled version if available
                if (is_compiled[current_ip]) {
                    // Execute native x86-64 code (fast path!)
                    // The entire loop runs in native code until exit condition is met
                    compiled_functions[current_ip](vm->locals, vm->stack, &vm->stack_top);

                    // Find where to continue after loop exit
                    // Scan for OP_JMP_IF_FALSE and use its target
                    int scan = current_ip;
                    while (scan < MAX_CODE) {
                        uint8_t op = vm->code[scan];
                        if (op == OP_JMP_IF_FALSE) {
                            int32_t offset = *(int32_t*)(&vm->code[scan + 1]);
                            vm->ip = scan + 5 + offset;  // Jump to loop exit
                            break;
                        }
                        if (op == OP_PUSH) scan += 9;
                        else if (op == OP_LOAD_LOCAL || op == OP_STORE_LOCAL) scan += 2;
                        else if (op == OP_JMP) scan += 5;
                        else if (op == OP_HALT) break;
                        else scan += 1;
                    }
                    continue;
                }
            }
        }

        // Regular interpretation
        uint8_t instruction = vm->code[vm->ip++];

        switch (instruction) {
            case OP_PUSH: {
                int64_t value = *(int64_t*)(&vm->code[vm->ip]);
                vm->ip += 8;
                vm->stack[vm->stack_top++] = value;
                break;
            }

            case OP_POP: {
                vm->stack_top--;
                break;
            }

            case OP_DUP: {
                int64_t value = vm->stack[vm->stack_top - 1];
                vm->stack[vm->stack_top++] = value;
                break;
            }

            case OP_ADD: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = a + b;
                break;
            }

            case OP_SUB: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = a - b;
                break;
            }

            case OP_MUL: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = a * b;
                break;
            }

            case OP_DIV: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                if (b == 0) {
                    fprintf(stderr, "Runtime error: Division by zero\n");
                    exit(1);
                }
                vm->stack[vm->stack_top++] = a / b;
                break;
            }

            case OP_MOD: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                if (b == 0) {
                    fprintf(stderr, "Runtime error: Division by zero\n");
                    exit(1);
                }
                vm->stack[vm->stack_top++] = a % b;
                break;
            }

            case OP_NEG: {
                vm->stack[vm->stack_top - 1] = -vm->stack[vm->stack_top - 1];
                break;
            }

            case OP_NOT: {
                int64_t value = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = !value;
                break;
            }

            case OP_EQ: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = (a == b) ? 1 : 0;
                break;
            }

            case OP_LT: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = (a < b) ? 1 : 0;
                break;
            }

            case OP_GT: {
                int64_t b = vm->stack[--vm->stack_top];
                int64_t a = vm->stack[--vm->stack_top];
                vm->stack[vm->stack_top++] = (a > b) ? 1 : 0;
                break;
            }

            case OP_JMP: {
                int32_t offset = *(int32_t*)(&vm->code[vm->ip]);
                vm->ip += 4;  // Skip past the 4-byte offset
                vm->ip += offset;
                break;
            }

            case OP_JMP_IF_FALSE: {
                int32_t offset = *(int32_t*)(&vm->code[vm->ip]);
                vm->ip += 4;
                // Peek at top of stack without popping (compiler emits separate OP_POP)
                int64_t condition = vm->stack[vm->stack_top - 1];
                if (!condition) {
                    vm->ip += offset;
                }
                break;
            }

            case OP_LOAD_LOCAL: {
                uint8_t local_idx = vm->code[vm->ip++];
                vm->stack[vm->stack_top++] = vm->locals[vm->frame_base + local_idx];
                break;
            }

            case OP_STORE_LOCAL: {
                uint8_t local_idx = vm->code[vm->ip++];
                vm->locals[vm->frame_base + local_idx] = vm->stack[--vm->stack_top];
                break;
            }

            case OP_PRINT: {
                int64_t value = vm->stack[--vm->stack_top];
                printf("%lld\n", (long long)value);
                break;
            }

            case OP_CALL: {
                uint8_t arity = vm->code[vm->ip++];
                int32_t func_addr = *(int32_t*)(&vm->code[vm->ip]);
                vm->ip += 4;

                if (vm->frame_count >= MAX_FRAMES) {
                    fprintf(stderr, "Runtime error: Call stack overflow\n");
                    exit(1);
                }

                CallFrame* frame = &vm->frames[vm->frame_count++];
                frame->return_ip = vm->ip;
                frame->frame_base = vm->frame_base;

                int new_base = vm->frame_base + MAX_LOCALS / MAX_FRAMES;
                vm->frame_base = new_base;

                for (int i = arity - 1; i >= 0; i--) {
                    vm->locals[vm->frame_base + i] = vm->stack[--vm->stack_top];
                }

                vm->ip = func_addr;
                break;
            }

            case OP_RETURN: {
                int64_t return_value = vm->stack[--vm->stack_top];

                if (vm->frame_count == 0) {
                    vm->stack[vm->stack_top++] = return_value;
                    free(is_compiled);
                    free(compiled_functions);
                    return;
                }

                CallFrame* frame = &vm->frames[--vm->frame_count];
                vm->ip = frame->return_ip;
                vm->frame_base = frame->frame_base;

                vm->stack[vm->stack_top++] = return_value;
                break;
            }

            case OP_NEW_ARRAY: {
                uint8_t count = vm->code[vm->ip++];

                if (vm->heap.count >= MAX_ARRAYS) {
                    fprintf(stderr, "Runtime error: Too many arrays\n");
                    exit(1);
                }

                ArrayObject* arr = malloc(sizeof(ArrayObject));
                arr->length = count;
                arr->data = malloc(sizeof(int64_t) * count);

                for (int i = count - 1; i >= 0; i--) {
                    arr->data[i] = vm->stack[--vm->stack_top];
                }

                int arr_idx = vm->heap.count;
                vm->heap.arrays[vm->heap.count++] = arr;
                vm->stack[vm->stack_top++] = arr_idx;
                break;
            }

            case OP_ARRAY_GET: {
                int64_t index = vm->stack[--vm->stack_top];
                int64_t arr_idx = vm->stack[--vm->stack_top];

                if (arr_idx < 0 || arr_idx >= vm->heap.count) {
                    fprintf(stderr, "Runtime error: Invalid array reference\n");
                    exit(1);
                }

                ArrayObject* arr = vm->heap.arrays[arr_idx];
                if (index < 0 || index >= arr->length) {
                    fprintf(stderr, "Runtime error: Array index out of bounds\n");
                    exit(1);
                }

                vm->stack[vm->stack_top++] = arr->data[index];
                break;
            }

            case OP_ARRAY_SET: {
                int64_t value = vm->stack[--vm->stack_top];
                int64_t index = vm->stack[--vm->stack_top];
                int64_t arr_idx = vm->stack[--vm->stack_top];

                if (arr_idx < 0 || arr_idx >= vm->heap.count) {
                    fprintf(stderr, "Runtime error: Invalid array reference\n");
                    exit(1);
                }

                ArrayObject* arr = vm->heap.arrays[arr_idx];
                if (index < 0 || index >= arr->length) {
                    fprintf(stderr, "Runtime error: Array index out of bounds\n");
                    exit(1);
                }

                arr->data[index] = value;
                break;
            }

            case OP_ARRAY_LEN: {
                int64_t arr_idx = vm->stack[--vm->stack_top];

                if (arr_idx < 0 || arr_idx >= vm->heap.count) {
                    fprintf(stderr, "Runtime error: Invalid array reference\n");
                    exit(1);
                }

                ArrayObject* arr = vm->heap.arrays[arr_idx];
                vm->stack[vm->stack_top++] = arr->length;
                break;
            }

            case OP_HALT: {
                free(is_compiled);
                free(compiled_functions);
                return;
            }

            default:
                fprintf(stderr, "Unknown opcode: %d\n", instruction);
                exit(1);
        }
    }
}
