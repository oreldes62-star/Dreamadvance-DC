/* gameplaySP - SuperH SH-4 (Sega Dreamcast) dynarec backend
 *
 * Copyright (C) 2006 Exophase <exophase@gmail.com>
 * SH-4 backend: DreamAdvance project, 2026.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * Design (follows the x86 backend: ARM registers live in memory)
 *
 *   r8  = &reg[0]     ARM r0-r15 reachable with mov.l @(disp,r8)
 *   r11 = &reg[16]    CPSR, mode, N/Z/C/V flag words, REG_SAVE*
 *   r12 = &sh4_fn_table[0]  handlers called from the translated code
 *   r9  = cycle counter (remaining cycles, signed)
 *   r10 = PC of the current block start (block prologue), so that PC
 *         constants are one or two adds away
 *   r4 (a0 = rv = arg0), r5 (a1 = arg1), r6 (a2), r7 (t0): operands
 *   r0-r3: scratch for the emitter
 *
 * Flags are 0/1 words in reg[REG_N_FLAG..REG_V_FLAG], as in the x86 and
 * interpreter code (so C helpers can read and write them directly).
 * Memory accesses call C functions (fast paths for EWRAM/IWRAM/ROM).
 * Block exits are "mov.l @(disp,PC),r0 ; jmp @r0" with a patchable
 * literal: linking blocks only writes data, never code.
 */

#ifndef SH4_EMIT_H
#define SH4_EMIT_H

/* ------------------------------------------------------------------ */
/* Host registers                                                      */

#define reg_r0      0
#define reg_s1      1
#define reg_s2      2
#define reg_s3      3
#define reg_a0      4
#define reg_a1      5
#define reg_a2      6
#define reg_t0      7
#define reg_rv      4
#define reg_arg0    4
#define reg_arg1    5
#define reg_base    8
#define reg_cycles  9
#define reg_pcb     10
#define reg_hi      11
#define reg_fn      12

/* Functions reachable from translated code: index in sh4_fn_table.
   The first 16 are one mov.l away (disp <= 60). */
enum
{
  SH4FN_execute_load_u8 = 0,
  SH4FN_write_tab,                /* data: sh4_write_fast (inline stores) */
  SH4FN_execute_load_u16,
  SH4FN_tag_tab,                  /* data: sh4_tag_fast (code tags) */
  SH4FN_execute_load_u32,
  SH4FN_execute_store_u8,
  SH4FN_execute_store_u16,
  SH4FN_execute_store_u32,
  SH4FN_execute_store_aligned_u32,
  SH4FN_sh4_update_gba,
  SH4FN_sh4_indirect_branch_arm,
  SH4FN_sh4_indirect_branch_thumb,
  SH4FN_sh4_indirect_branch_dual,
  SH4FN_execute_store_cpsr,
  SH4FN_execute_spsr_restore,
  SH4FN_sh4_shift_reg,
  /* 16+ : loaded through r0 */
  SH4FN_execute_swi,
  SH4FN_process_cheats,
  SH4FN_execute_arm_block_user,
  SH4FN_sh4_hle_div,
  SH4FN_sh4_hle_div_arm,
  SH4FN_execute_vram_arm,
  SH4FN_execute_vram_thumb,
  SH4FN_execute_load_s8,
  SH4FN_execute_load_s16,
  SH4FN_COUNT
};

extern u8 *sh4_write_fast[8 * 1024];
extern u8 *sh4_tag_fast[8 * 1024];
void sh4_update_gba(u32 pc);
void sh4_indirect_branch_arm(u32 address);
void sh4_indirect_branch_thumb(u32 address);
void sh4_indirect_branch_dual(u32 address);
void execute_vram_arm(u32 address);
void execute_vram_thumb(u32 address);
void execute_store_u8(u32 address, u32 value);
void execute_store_u16(u32 address, u32 value);
void execute_store_u32(u32 address, u32 value);
void execute_store_aligned_u32(u32 address, u32 value);

/* ------------------------------------------------------------------ */
/* Instruction encoding                                                */

#define sh4_emit16(v)                                                         \
  { *((u16 *)translation_ptr) = (u16)(v); translation_ptr += 2; }             \

#define sh4_nm(op, n, m, lo)   sh4_emit16((op << 12) | ((n) << 8) | ((m) << 4) | (lo))
#define sh4_n(op, n, lo)       sh4_emit16((op << 12) | ((n) << 8) | (lo))

#define sh4_mov(n, m)          sh4_nm(0x6, n, m, 0x3)
#define sh4_mov_imm(n, i)      sh4_emit16(0xE000 | ((n) << 8) | ((i) & 0xFF))
#define sh4_movl_ld_disp(n, m, d) sh4_nm(0x5, n, m, ((d) >> 2) & 0xF)  /* @(d,Rm) -> Rn */
#define sh4_movl_st_disp(n, m, d) sh4_nm(0x1, n, m, ((d) >> 2) & 0xF)  /* Rm -> @(d,Rn) */
#define sh4_movl_ld_r0(n, m)   sh4_nm(0x0, n, m, 0xE)   /* @(r0,Rm) -> Rn */
#define sh4_movl_st_r0(n, m)   sh4_nm(0x0, n, m, 0x6)   /* Rm -> @(r0,Rn) */
#define sh4_movl_ld(n, m)      sh4_nm(0x6, n, m, 0x2)   /* @Rm -> Rn */
#define sh4_movl_st(n, m)      sh4_nm(0x2, n, m, 0x2)   /* Rm -> @Rn */
#define sh4_movl_pc(n, d)      sh4_emit16(0xD000 | ((n) << 8) | ((d) & 0xFF))
#define sh4_add(n, m)          sh4_nm(0x3, n, m, 0xC)
#define sh4_add_imm(n, i)      sh4_emit16(0x7000 | ((n) << 8) | ((i) & 0xFF))
#define sh4_addc(n, m)         sh4_nm(0x3, n, m, 0xE)
#define sh4_addv(n, m)         sh4_nm(0x3, n, m, 0xF)
#define sh4_sub(n, m)          sh4_nm(0x3, n, m, 0x8)   /* Rn -= Rm */
#define sh4_subc(n, m)         sh4_nm(0x3, n, m, 0xA)
#define sh4_subv(n, m)         sh4_nm(0x3, n, m, 0xB)
#define sh4_neg(n, m)          sh4_nm(0x6, n, m, 0xB)
#define sh4_and(n, m)          sh4_nm(0x2, n, m, 0x9)
#define sh4_or(n, m)           sh4_nm(0x2, n, m, 0xB)
#define sh4_xor(n, m)          sh4_nm(0x2, n, m, 0xA)
#define sh4_not(n, m)          sh4_nm(0x6, n, m, 0x7)
#define sh4_tst(n, m)          sh4_nm(0x2, n, m, 0x8)
#define sh4_and_r0(i)          sh4_emit16(0xC900 | ((i) & 0xFF))
#define sh4_or_r0(i)           sh4_emit16(0xCB00 | ((i) & 0xFF))
#define sh4_xor_r0(i)          sh4_emit16(0xCA00 | ((i) & 0xFF))
#define sh4_tst_r0(i)          sh4_emit16(0xC800 | ((i) & 0xFF))
#define sh4_cmpeq(n, m)        sh4_nm(0x3, n, m, 0x0)
#define sh4_cmphs(n, m)        sh4_nm(0x3, n, m, 0x2)   /* T = Rn >= Rm (unsigned) */
#define sh4_cmpeq_r0(i)        sh4_emit16(0x8800 | ((i) & 0xFF))
#define sh4_cmppz(n)           sh4_n(0x4, n, 0x11)      /* T = Rn >= 0 */
#define sh4_movt(n)            sh4_n(0x0, n, 0x29)
#define sh4_clrt()             sh4_emit16(0x0008)
#define sh4_sett()             sh4_emit16(0x0018)
#define sh4_shll(n)            sh4_n(0x4, n, 0x00)
#define sh4_shlr(n)            sh4_n(0x4, n, 0x01)
#define sh4_shar(n)            sh4_n(0x4, n, 0x21)
#define sh4_shll2(n)           sh4_n(0x4, n, 0x08)
#define sh4_shlr2(n)           sh4_n(0x4, n, 0x09)
#define sh4_shll8(n)           sh4_n(0x4, n, 0x18)
#define sh4_shlr8(n)           sh4_n(0x4, n, 0x19)
#define sh4_shll16(n)          sh4_n(0x4, n, 0x28)
#define sh4_shlr16(n)          sh4_n(0x4, n, 0x29)
#define sh4_rotl(n)            sh4_n(0x4, n, 0x04)
#define sh4_rotr(n)            sh4_n(0x4, n, 0x05)
#define sh4_rotcr(n)           sh4_n(0x4, n, 0x25)
#define sh4_shld(n, m)         sh4_nm(0x4, n, m, 0xD)
#define sh4_shad(n, m)         sh4_nm(0x4, n, m, 0xC)
#define sh4_mull(n, m)         sh4_nm(0x0, n, m, 0x7)
#define sh4_dmuls(n, m)        sh4_nm(0x3, n, m, 0xD)
#define sh4_dmulu(n, m)        sh4_nm(0x3, n, m, 0x5)
#define sh4_sts_macl(n)        sh4_n(0x0, n, 0x1A)
#define sh4_sts_mach(n)        sh4_n(0x0, n, 0x0A)
#define sh4_extub(n, m)        sh4_nm(0x6, n, m, 0xC)
#define sh4_extuw(n, m)        sh4_nm(0x6, n, m, 0xD)
#define sh4_jmp(n)             sh4_n(0x4, n, 0x2B)
#define sh4_jsr(n)             sh4_n(0x4, n, 0x0B)
#define sh4_nop()              sh4_emit16(0x0009)
#define sh4_bra(d)             sh4_emit16(0xA000 | ((d) & 0xFFF))
#define sh4_bt(d)              sh4_emit16(0x8900 | ((d) & 0xFF))
#define sh4_bf(d)              sh4_emit16(0x8B00 | ((d) & 0xFF))

/* Forward conditional branch over a short known sequence: emit with a 0
   displacement, then fix it with sh4_patch_bt_bf once the target is
   known (target = branch address + 4 + disp * 2). */
#define sh4_patch_short(at, target)                                           \
  *((u16 *)(at)) = (*((u16 *)(at)) & 0xFF00) |                                \
   ((((target) - ((at) + 4)) >> 1) & 0xFF)                                    \

/* ------------------------------------------------------------------ */
/* 32-bit constants                                                    */

static inline int sh4_s8(s32 v) { return v >= -128 && v <= 127; }

/* Inline literal: mov.l @(d,PC),Rn ; bra over ; nop ; [pad] ; .long */
#define sh4_emit_literal_load(rn, value)                                      \
{                                                                             \
  if (((uintptr_t)translation_ptr & 3) == 0)                                  \
  {                                                                           \
    sh4_movl_pc(rn, 1);     /* literal at +8 */                               \
    sh4_bra(3);             /* to +12 */                                      \
    sh4_nop();                                                                \
    sh4_emit16(0x0009);     /* pad */                                         \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    sh4_movl_pc(rn, 1);     /* literal at +6 */                               \
    sh4_bra(2);             /* to +10 */                                      \
    sh4_nop();                                                                \
  }                                                                           \
  *((u32 *)translation_ptr) = (u32)(value);                                   \
  translation_ptr += 4;                                                       \
}                                                                             \

static inline int sh4_try_short_imm(u8 **tp, u32 rn, u32 value)
{
  u8 *translation_ptr = *tp;
  s32 v = (s32)value;
  if (sh4_s8(v))
  {
    sh4_mov_imm(rn, v);
  }
  else if (value <= 0xFF)
  {
    sh4_mov_imm(rn, value);
    sh4_extub(rn, rn);
  }
  else if ((value & 0xFF) == 0 && sh4_s8((s32)value >> 8))
  {
    sh4_mov_imm(rn, (s32)value >> 8);
    sh4_shll8(rn);
  }
  else if ((value & 0xFFFF) == 0 && sh4_s8((s32)value >> 16))
  {
    sh4_mov_imm(rn, (s32)value >> 16);
    sh4_shll16(rn);
  }
  else if ((value & 0xFFFFFF) == 0)
  {
    sh4_mov_imm(rn, (s32)value >> 24);
    sh4_shll16(rn);
    sh4_shll8(rn);
  }
  else if (value == 0xFFFF)
  {
    sh4_mov_imm(rn, -1);
    sh4_extuw(rn, rn);
  }
  else
    return 0;
  *tp = translation_ptr;
  return 1;
}

#define sh4_load_imm(rn, value)                                               \
  if (!sh4_try_short_imm(&translation_ptr, (rn), (u32)(value)))               \
  {                                                                           \
    sh4_emit_literal_load((rn), (value));                                     \
  }                                                                           \

/* Rn += imm (any value) */
#define sh4_add_any(rn, value)                                                \
{                                                                             \
  s32 _v = (s32)(value);                                                      \
  if (_v == 0) { }                                                            \
  else if (sh4_s8(_v)) { sh4_add_imm(rn, _v); }                               \
  else if (_v >= -256 && _v <= 254)                                           \
  {                                                                           \
    sh4_add_imm(rn, _v / 2);                                                  \
    sh4_add_imm(rn, _v - (_v / 2));                                           \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    sh4_load_imm(reg_s3, _v);                                                 \
    sh4_add(rn, reg_s3);                                                      \
  }                                                                           \
}                                                                             \

/* Constant shifts (do not touch T unless noted) */
#define sh4_shift_left_n(rn, n)                                               \
{                                                                             \
  u32 _n = (n);                                                               \
  if (_n == 1) { sh4_shll(rn); }                                              \
  else if (_n == 2) { sh4_shll2(rn); }                                        \
  else if (_n == 8) { sh4_shll8(rn); }                                        \
  else if (_n == 16) { sh4_shll16(rn); }                                      \
  else if (_n == 3) { sh4_shll2(rn); sh4_shll(rn); }                          \
  else if (_n == 4) { sh4_shll2(rn); sh4_shll2(rn); }                         \
  else if (_n == 24) { sh4_shll16(rn); sh4_shll8(rn); }                       \
  else if (_n) { sh4_mov_imm(reg_r0, _n); sh4_shld(rn, reg_r0); }             \
}                                                                             \

#define sh4_shift_right_n(rn, n)                                              \
{                                                                             \
  u32 _n = (n);                                                               \
  if (_n == 1) { sh4_shlr(rn); }                                              \
  else if (_n == 2) { sh4_shlr2(rn); }                                        \
  else if (_n == 8) { sh4_shlr8(rn); }                                        \
  else if (_n == 16) { sh4_shlr16(rn); }                                      \
  else if (_n == 3) { sh4_shlr2(rn); sh4_shlr(rn); }                          \
  else if (_n == 24) { sh4_shlr16(rn); sh4_shlr8(rn); }                       \
  else if (_n) { sh4_mov_imm(reg_r0, -(s32)_n); sh4_shld(rn, reg_r0); }       \
}                                                                             \

#define sh4_shift_right_arith_n(rn, n)                                        \
{                                                                             \
  u32 _n = (n);                                                               \
  if (_n == 1) { sh4_shar(rn); }                                              \
  else if (_n) { sh4_mov_imm(reg_r0, -(s32)_n); sh4_shad(rn, reg_r0); }       \
}                                                                             \

#define sh4_rotate_right_n(rn, n)                                             \
{                                                                             \
  u32 _n = (n) & 31;                                                          \
  if (_n == 1) { sh4_rotr(rn); }                                              \
  else if (_n == 31) { sh4_rotl(rn); }                                        \
  else if (_n == 16)                                                          \
  {                                                                           \
    sh4_mov(reg_r0, rn); sh4_shll16(reg_r0); sh4_shlr16(rn);                  \
    sh4_or(rn, reg_r0);                                                       \
  }                                                                           \
  else if (_n)                                                                \
  {                                                                           \
    sh4_mov(reg_s1, rn);                                                      \
    sh4_mov_imm(reg_r0, -(s32)_n); sh4_shld(rn, reg_r0);                      \
    sh4_mov_imm(reg_r0, 32 - _n); sh4_shld(reg_s1, reg_r0);                   \
    sh4_or(rn, reg_s1);                                                       \
  }                                                                           \
}                                                                             \

/* ------------------------------------------------------------------ */
/* ARM register file access                                            */

#define sh4_load_reg_n(rn, idx)                                               \
  if ((idx) < 16) { sh4_movl_ld_disp(rn, reg_base, (idx) * 4); }              \
  else if ((idx) < 32) { sh4_movl_ld_disp(rn, reg_hi, ((idx) - 16) * 4); }    \
  else { sh4_mov_imm(reg_r0, (idx) * 4); sh4_movl_ld_r0(rn, reg_base); }      \

#define sh4_store_reg_n(rn, idx)                                              \
  if ((idx) < 16) { sh4_movl_st_disp(reg_base, rn, (idx) * 4); }              \
  else if ((idx) < 32) { sh4_movl_st_disp(reg_hi, rn, ((idx) - 16) * 4); }    \
  else { sh4_mov_imm(reg_r0, (idx) * 4); sh4_movl_st_r0(reg_base, rn); }      \

/* T -> flag word */
#define sh4_store_t_flag(flag)                                                \
  sh4_movt(reg_s1);                                                           \
  sh4_store_reg_n(reg_s1, flag)                                               \

/* !T -> flag word */
#define sh4_store_not_t_flag(flag)                                            \
  sh4_movt(reg_r0);                                                           \
  sh4_xor_r0(1);                                                              \
  sh4_store_reg_n(reg_r0, flag)                                               \

#define generate_load_reg(ireg, reg_index)                                    \
  sh4_load_reg_n(reg_##ireg, reg_index)                                       \

#define generate_store_reg(ireg, reg_index)                                   \
  sh4_store_reg_n(reg_##ireg, reg_index)                                      \

#define generate_load_imm(ireg, imm)                                          \
  sh4_load_imm(reg_##ireg, (imm))                                             \

#define generate_load_pc(ireg, new_pc)                                        \
{                                                                             \
  s32 _d = (s32)((u32)(new_pc) - (u32)stored_pc);                             \
  if (_d >= -256 && _d <= 254)                                                \
  {                                                                           \
    sh4_mov(reg_##ireg, reg_pcb);                                             \
    sh4_add_any(reg_##ireg, _d);                                              \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    sh4_load_imm(reg_##ireg, (new_pc));                                       \
  }                                                                           \
}                                                                             \

#define generate_store_reg_i32(imm32, reg_index)                              \
  sh4_load_imm(reg_s2, (imm32));                                              \
  sh4_store_reg_n(reg_s2, reg_index)                                          \

#define generate_mov(ireg_dest, ireg_src)                                     \
  if (reg_##ireg_dest != reg_##ireg_src) { sh4_mov(reg_##ireg_dest, reg_##ireg_src); } \

#define generate_add(d, s)   sh4_add(reg_##d, reg_##s)
#define generate_sub(d, s)   sh4_sub(reg_##d, reg_##s)
#define generate_and(d, s)   sh4_and(reg_##d, reg_##s)
#define generate_or(d, s)    sh4_or(reg_##d, reg_##s)
#define generate_xor(d, s)   sh4_xor(reg_##d, reg_##s)
#define generate_not(ireg)   sh4_not(reg_##ireg, reg_##ireg)

#define generate_add_imm(ireg, imm)   sh4_add_any(reg_##ireg, (s32)(imm))
#define generate_sub_imm(ireg, imm)   sh4_add_any(reg_##ireg, -(s32)(imm))

#define generate_and_imm(ireg, imm)                                           \
  sh4_load_imm(reg_s2, (u32)(imm));                                           \
  sh4_and(reg_##ireg, reg_s2)                                                 \

#define generate_xor_imm(ireg, imm)                                           \
  sh4_load_imm(reg_s2, (u32)(imm));                                           \
  sh4_xor(reg_##ireg, reg_s2)                                                 \

#define generate_shift_left(ireg, imm)             sh4_shift_left_n(reg_##ireg, imm)
#define generate_shift_right(ireg, imm)            sh4_shift_right_n(reg_##ireg, imm)
#define generate_shift_right_arithmetic(ireg, imm) sh4_shift_right_arith_n(reg_##ireg, imm)
#define generate_rotate_right(ireg, imm)           sh4_rotate_right_n(reg_##ireg, imm)

#define generate_multiply(ireg)                                               \
  sh4_mull(reg_a0, reg_##ireg);                                               \
  sh4_sts_macl(reg_a0)                                                        \

/* a1:a0 = a0 * ireg */
#define generate_multiply_s64(ireg)                                           \
  sh4_dmuls(reg_a0, reg_##ireg);                                              \
  sh4_sts_macl(reg_a0);                                                       \
  sh4_sts_mach(reg_a1)                                                        \

#define generate_multiply_u64(ireg)                                           \
  sh4_dmulu(reg_a0, reg_##ireg);                                              \
  sh4_sts_macl(reg_a0);                                                       \
  sh4_sts_mach(reg_a1)                                                        \

#define generate_multiply_s64_add(ireg_src, ireg_lo, ireg_hi)                 \
  generate_multiply_s64(ireg_src);                                            \
  sh4_clrt();                                                                 \
  sh4_addc(reg_a0, reg_##ireg_lo);                                            \
  sh4_addc(reg_a1, reg_##ireg_hi)                                             \

#define generate_multiply_u64_add(ireg_src, ireg_lo, ireg_hi)                 \
  generate_multiply_u64(ireg_src);                                            \
  sh4_clrt();                                                                 \
  sh4_addc(reg_a0, reg_##ireg_lo);                                            \
  sh4_addc(reg_a1, reg_##ireg_hi)                                             \

/* Calls: handlers table in r12 */
#define sh4_emit_call(fnidx)                                                  \
  if ((fnidx) < 16) { sh4_movl_ld_disp(reg_r0, reg_fn, (fnidx) * 4); }        \
  else { sh4_mov_imm(reg_r0, (fnidx) * 4); sh4_movl_ld_r0(reg_r0, reg_fn); }  \
  sh4_jsr(reg_r0);                                                            \
  sh4_nop()                                                                   \

#define sh4_emit_jump(fnidx)                                                  \
  if ((fnidx) < 16) { sh4_movl_ld_disp(reg_r0, reg_fn, (fnidx) * 4); }        \
  else { sh4_mov_imm(reg_r0, (fnidx) * 4); sh4_movl_ld_r0(reg_r0, reg_fn); }  \
  sh4_jmp(reg_r0);                                                            \
  sh4_nop()                                                                   \

/* asm stubs: result (if any) already in r4 */
#define generate_function_call(name)    sh4_emit_call(SH4FN_##name)

/* C functions: result comes back in r0 */
#define generate_c_function_call(name)                                        \
  sh4_emit_call(SH4FN_##name);                                                \
  sh4_mov(reg_rv, reg_r0)                                                     \

/* Memory handlers are C functions too */
#define generate_load_call(name)        generate_c_function_call(name)

/* Loads: inline path for EWRAM / IWRAM / VRAM / ROM through the biased
   map in r13 (sh4_read_fast, see gba_memory.c), r14 = 0x10000000.
   Anything else (unaligned, I/O, BIOS, unmapped ROM page) goes to the C
   handler.  a0 = address in, rv (= a0) = value out. */
#define sh4_movb_ld_r0(n, m)   sh4_nm(0x0, n, m, 0xC)   /* @(r0,Rm) -> Rn, sign-ext */
#define sh4_movw_ld_r0(n, m)   sh4_nm(0x0, n, m, 0xD)
#define sh4_fast_map_reg   13
#define sh4_fast_limit_reg 14

#define sh4_patch_bra(at, target)                                               *((u16 *)(at)) = 0xA000 | ((((target) - ((at) + 4)) >> 1) & 0xFFF)          
#define sh4_fast_load_body_u32()                                              \
  sh4_tst_r0(3); _sl[_ns++] = translation_ptr; sh4_bf(0);                     \
  sh4_movl_ld_r0(reg_rv, reg_s1);                                             \
  _bd = translation_ptr; sh4_bra(0); sh4_nop()

#define sh4_fast_load_body_u16()                                              \
  sh4_tst_r0(1); _sl[_ns++] = translation_ptr; sh4_bf(0);                     \
  sh4_movw_ld_r0(reg_rv, reg_s1);                                             \
  _bd = translation_ptr; sh4_bra(0); sh4_extuw(reg_rv, reg_rv)

#define sh4_fast_load_body_s16()                                              \
  sh4_tst_r0(1); _sl[_ns++] = translation_ptr; sh4_bf(0);                     \
  sh4_movw_ld_r0(reg_rv, reg_s1);                                             \
  _bd = translation_ptr; sh4_bra(0); sh4_nop()

#define sh4_fast_load_body_u8()                                               \
  sh4_movb_ld_r0(reg_rv, reg_s1);                                             \
  _bd = translation_ptr; sh4_bra(0); sh4_extub(reg_rv, reg_rv)

#define sh4_fast_load_body_s8()                                               \
  sh4_movb_ld_r0(reg_rv, reg_s1);                                             \
  _bd = translation_ptr; sh4_bra(0); sh4_nop()

#define generate_fast_load(type, load_pc)                                     \
  {                                                                           \
  u8 *_sl[3]; u8 *_bd; int _ns = 0, _k;                                       \
  sh4_cmphs(reg_a0, sh4_fast_limit_reg);                                      \
  _sl[_ns++] = translation_ptr; sh4_bt(0);                                    \
  sh4_mov(reg_r0, reg_a0);                                                    \
  sh4_mov_imm(reg_s1, -15);                                                   \
  sh4_shld(reg_r0, reg_s1);                                                   \
  sh4_shll2(reg_r0);                                                          \
  sh4_movl_ld_r0(reg_s1, sh4_fast_map_reg);                                   \
  sh4_tst(reg_s1, reg_s1);                                                    \
  _sl[_ns++] = translation_ptr; sh4_bt(0);                                    \
  sh4_mov(reg_r0, reg_a0);                                                    \
  sh4_fast_load_body_##type();                                                \
  for (_k = 0; _k < _ns; _k++)                                                \
  sh4_patch_short(_sl[_k], translation_ptr);                                  \
  generate_load_pc(a1, load_pc);                                              \
  generate_load_call(execute_load_##type);                                    \
  sh4_patch_bra(_bd, translation_ptr);                                        \
  }

/* Stores: inline path for EWRAM / IWRAM through sh4_write_fast (biased
   data pointers) and sh4_tag_fast (biased pointers to the code tags);
   a store over translated code (tag != 0) is done again by the C
   handler, which raises the SMC alert.  a0 = address, a1 = value. */
#define sh4_movb_st_r0(n, m)   sh4_nm(0x0, n, m, 0x4)   /* Rm -> @(r0,Rn) */
#define sh4_movw_st_r0(n, m)   sh4_nm(0x0, n, m, 0x5)

/* s3 = page index * 4, s1 = biased data pointer, r0 = address */
#define sh4_fast_store_tag_check(load_op)                                     \
  sh4_mov(reg_s1, reg_r0);                                                    \
  sh4_mov(reg_r0, reg_s3);                                                    \
  sh4_movl_ld_disp(reg_s2, reg_fn, SH4FN_tag_tab * 4);                        \
  sh4_movl_ld_r0(reg_s2, reg_s2);                                             \
  sh4_mov(reg_r0, reg_s1);                                                    \
  load_op(reg_s2, reg_s2);                                                    \
  sh4_tst(reg_s2, reg_s2);                                                    \
  _sl[_ns++] = translation_ptr; sh4_bf(0)                                     \

#define sh4_fast_store_body_u32()                                             \
  sh4_mov_imm(reg_s2, -4); sh4_and(reg_r0, reg_s2);                           \
  sh4_movl_st_r0(reg_s1, reg_a1);                                             \
  sh4_fast_store_tag_check(sh4_movl_ld_r0)                                    \

#define sh4_fast_store_body_aligned_u32()                                     \
  sh4_mov_imm(reg_s2, -4); sh4_and(reg_r0, reg_s2);                           \
  sh4_movl_st_r0(reg_s1, reg_a1)                                              \

#define sh4_fast_store_body_u16()                                             \
  sh4_mov_imm(reg_s2, -2); sh4_and(reg_r0, reg_s2);                           \
  sh4_movw_st_r0(reg_s1, reg_a1);                                             \
  sh4_fast_store_tag_check(sh4_movw_ld_r0)                                    \

#define sh4_fast_store_body_u8()                                              \
  sh4_shlr16(reg_r0); sh4_shlr8(reg_r0);       /* VRAM: C handler */          \
  sh4_cmpeq_r0(6);                                                            \
  _sl[_ns++] = translation_ptr; sh4_bt(0);                                    \
  sh4_mov(reg_r0, reg_a0);                                                    \
  sh4_movb_st_r0(reg_s1, reg_a1);                                             \
  sh4_fast_store_tag_check(sh4_movb_ld_r0)                                    \

#define generate_fast_store(type, slow_prologue)                              \
{                                                                             \
  u8 *_sl[4]; u8 *_bd; int _ns = 0, _k;                                       \
  sh4_cmphs(reg_a0, sh4_fast_limit_reg);                                      \
  _sl[_ns++] = translation_ptr; sh4_bt(0);                                    \
  sh4_mov(reg_s3, reg_a0);                                                    \
  sh4_mov_imm(reg_s1, -15);                                                   \
  sh4_shld(reg_s3, reg_s1);                                                   \
  sh4_shll2(reg_s3);                                                          \
  sh4_mov(reg_r0, reg_s3);                                                    \
  sh4_movl_ld_disp(reg_s1, reg_fn, SH4FN_write_tab * 4);                      \
  sh4_movl_ld_r0(reg_s1, reg_s1);                                             \
  sh4_tst(reg_s1, reg_s1);                                                    \
  _sl[_ns++] = translation_ptr; sh4_bt(0);                                    \
  sh4_mov(reg_r0, reg_a0);                                                    \
  sh4_fast_store_body_##type();                                               \
  _bd = translation_ptr; sh4_bra(0); sh4_nop();                               \
  for (_k = 0; _k < _ns; _k++)                                                \
    sh4_patch_short(_sl[_k], translation_ptr);                                \
  slow_prologue;                                                              \
  generate_function_call(execute_store_##type);                               \
  sh4_patch_bra(_bd, translation_ptr);                                        \
}                                                                             \

#define generate_cycle_update()                                               \
  while (cycle_count > 0)                                                     \
  {                                                                           \
    u32 _c = cycle_count > 128 ? 128 : cycle_count;                           \
    sh4_add_imm(reg_cycles, -(s32)_c);                                        \
    cycle_count -= _c;                                                        \
  }                                                                           \
  cycle_count = 0                                                             \

/* Absolute jump with a patchable literal; writeback = literal address */
#define sh4_emit_jump_filler(writeback_location)                              \
{                                                                             \
  if (((uintptr_t)translation_ptr & 3) == 0)                                  \
  {                                                                           \
    sh4_movl_pc(reg_r0, 1);                                                   \
    sh4_jmp(reg_r0);                                                          \
    sh4_nop();                                                                \
    sh4_emit16(0x0009);                                                       \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    sh4_movl_pc(reg_r0, 1);                                                   \
    sh4_jmp(reg_r0);                                                          \
    sh4_nop();                                                                \
  }                                                                           \
  (writeback_location) = translation_ptr;                                     \
  *((u32 *)translation_ptr) = 0;                                              \
  translation_ptr += 4;                                                       \
}                                                                             \

#define generate_branch_patch_unconditional(dest, offset)                     \
  *((u32 *)(dest)) = (u32)(uintptr_t)(offset)                                 \

/* Conditional skips are "b[tf] +1 ; bra target ; nop": dest is the bra */
#define generate_branch_patch_conditional(dest, offset)                       \
  *((u16 *)(dest)) = 0xA000 |                                                 \
   ((((u8 *)(offset) - ((u8 *)(dest) + 4)) >> 1) & 0xFFF)                     \

/* Skip the following code when T == skip_t (backpatch_address = bra) */
#define sh4_emit_skip_if_t(skip_t)                                            \
  if (skip_t) { sh4_bf(1); } else { sh4_bt(1); }                              \
  backpatch_address = translation_ptr;                                        \
  sh4_bra(0);                                                                 \
  sh4_nop()                                                                   \

/* Idle loops: a short Thumb loop that only reads memory and compares,
   with no value carried from one turn to the next (waiting for a flag
   set by an interrupt, for VCOUNT...).  Each turn would only burn time:
   when the branch back is taken, the time slice ends at once (as with
   gpSP's per-game idle_loop_target_pc). */
static int sh4_idle_hint = 0;

static int sh4_thumb_idle_loop(u32 target, u32 branch_pc)
{
  u32 written = 0, defined = 0, a;
  u8 *page;
  if (target >= branch_pc || branch_pc - target > 32 ||
      (target >> 15) != (branch_pc >> 15) || branch_pc >= 0x10000000)
    return 0;
  page = memory_map_read[target >> 15];
  if (!page)
    return 0;
  /* two passes: registers written, then no read before the write */
  for (int pass = 0; pass < 2; pass++)
  {
    defined = 0;
    for (a = target; a < branch_pc; a += 2)
    {
      u32 op = *(u16 *)(page + (a & 0x7FFF));
      u32 rd = 0, rs = 0, w = 0;     /* masks of read / written registers */
      u32 r = 0;
      if (op < 0x1800)                       /* shift by immediate */
      { r = 1 << ((op >> 3) & 7); w = 1 << (op & 7); }
      else if (op < 0x2000)                  /* add / sub */
      {
        r = 1 << ((op >> 3) & 7);
        if (!(op & 0x400)) r |= 1 << ((op >> 6) & 7);
        w = 1 << (op & 7);
      }
      else if (op < 0x4000)                  /* mov / cmp / add / sub imm8 */
      {
        u32 o = (op >> 11) & 3, n = 1 << ((op >> 8) & 7);
        if (o == 0) w = n;
        else if (o == 1) r = n;
        else { r = n; w = n; }
      }
      else if (op < 0x4400)                  /* ALU */
      {
        u32 o = (op >> 6) & 15, d = 1 << (op & 7), sr = 1 << ((op >> 3) & 7);
        if (o == 8 || o == 10 || o == 11) r = d | sr;        /* tst cmp cmn */
        else if (o == 9 || o == 15) { r = sr; w = d; }       /* neg mvn */
        else { r = d | sr; w = d; }
      }
      else if (op < 0x4800)                  /* hi registers */
      {
        u32 o = (op >> 8) & 3;
        u32 d = (op & 7) | ((op >> 4) & 8), sr = (op >> 3) & 15;
        if (o == 3 || d == 15) return 0;     /* bx, pc written */
        if (o == 1) r = (1 << d) | (1 << sr);
        else if (o == 2) { r = 1 << sr; w = 1 << d; }
        else { r = (1 << d) | (1 << sr); w = 1 << d; }
        r &= 0x7FFF;                         /* pc reads are constants */
      }
      else if (op < 0x5000)                  /* ldr pc-relative */
      { w = 1 << ((op >> 8) & 7); }
      else if (op < 0x6000)                  /* ld/st register offset */
      {
        u32 o = (op >> 9) & 7;
        if (o < 3) return 0;                 /* stores */
        r = (1 << ((op >> 3) & 7)) | (1 << ((op >> 6) & 7));
        w = 1 << (op & 7);
      }
      else if (op < 0x9000)                  /* ld/st immediate offset */
      {
        if (!(op & 0x800)) return 0;         /* stores */
        r = 1 << ((op >> 3) & 7);
        w = 1 << (op & 7);
      }
      else if (op < 0xA000)                  /* sp-relative */
      {
        if (!(op & 0x800)) return 0;
        r = 1 << 13;
        w = 1 << ((op >> 8) & 7);
      }
      else
        return 0;
      (void)rd; (void)rs;
      if (pass == 1 && (r & written & ~defined))
        return 0;                            /* value carried between turns */
      defined |= w;
      written |= w;
    }
  }
  return 1;
}

#define generate_branch_no_cycle_update(writeback_location, new_pc)           \
  if(pc == idle_loop_target_pc || sh4_idle_hint)                              \
  {                                                                           \
    sh4_mov_imm(reg_cycles, 0);                                               \
    generate_load_pc(a0, new_pc);                                             \
    generate_function_call(sh4_update_gba);                                   \
    sh4_emit_jump_filler(writeback_location);                                 \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    u8 *_skip;                                                                \
    sh4_cmppz(reg_cycles);                                                    \
    _skip = translation_ptr;                                                  \
    sh4_bt(0);                                                                \
    generate_load_pc(a0, new_pc);                                             \
    generate_function_call(sh4_update_gba);                                   \
    sh4_patch_short(_skip, translation_ptr);                                  \
    sh4_emit_jump_filler(writeback_location);                                 \
  }                                                                           \

#define generate_branch_cycle_update(writeback_location, new_pc)              \
  generate_cycle_update();                                                    \
  generate_branch_no_cycle_update(writeback_location, new_pc)                 \

/* a0 holds the destination */
#define generate_indirect_branch_cycle_update(type)                           \
  generate_cycle_update();                                                    \
  sh4_emit_jump(SH4FN_sh4_indirect_branch_##type)                             \

#define generate_indirect_branch_no_cycle_update(type)                        \
  sh4_emit_jump(SH4FN_sh4_indirect_branch_##type)                             \

/* Block entry: r10 = PC of the block (PC constants are r10 + delta) */
#define block_prologue_size 0
#define generate_block_prologue()                                             \
  sh4_emit_literal_load(reg_pcb, stored_pc)                                   \

#define generate_block_extra_vars()                                           \
  u32 stored_pc = pc                                                          \

#define generate_block_extra_vars_arm()                                       \
  generate_block_extra_vars()                                                 \

#define generate_block_extra_vars_thumb()                                     \
  generate_block_extra_vars()                                                 \

/* VRAM is mutable code: a tiny stub that enters the interpreter */
#define HAVE_VRAM_INTERPRETER
#define generate_vram_interpreter(type)                                       \
  generate_block_prologue();                                                  \
  generate_load_pc(a0, pc);                                                   \
  sh4_emit_jump(SH4FN_execute_vram_##type)                                    \

#define generate_indirect_branch_arm()                                        \
  {                                                                           \
    if(condition == 0x0E)                                                     \
    {                                                                         \
      generate_indirect_branch_cycle_update(arm);                             \
    }                                                                         \
    else                                                                      \
    {                                                                         \
      generate_indirect_branch_no_cycle_update(arm);                          \
    }                                                                         \
  }                                                                           \

#define generate_indirect_branch_dual()                                       \
  {                                                                           \
    if(condition == 0x0E)                                                     \
    {                                                                         \
      generate_indirect_branch_cycle_update(dual);                            \
    }                                                                         \
    else                                                                      \
    {                                                                         \
      generate_indirect_branch_no_cycle_update(dual);                         \
    }                                                                         \
  }                                                                           \

#define emit_trace_thumb_instruction(pc)
#define emit_trace_arm_instruction(pc)

#define check_generate_n_flag   (flag_status & 0x08)
#define check_generate_z_flag   (flag_status & 0x04)
#define check_generate_c_flag   (flag_status & 0x02)
#define check_generate_v_flag   (flag_status & 0x01)

/* ------------------------------------------------------------------ */
/* Flags                                                               */

/* N and Z of a result register */
#define sh4_update_nz(rres)                                                   \
  if (check_generate_z_flag)                                                  \
  {                                                                           \
    sh4_tst(rres, rres);                                                      \
    sh4_store_t_flag(REG_Z_FLAG);                                             \
  }                                                                           \
  if (check_generate_n_flag)                                                  \
  {                                                                           \
    sh4_mov(reg_s1, rres);                                                    \
    sh4_rotl(reg_s1);                                                         \
    sh4_mov(reg_r0, reg_s1);                                                  \
    sh4_and_r0(1);                                                            \
    sh4_store_reg_n(reg_r0, REG_N_FLAG);                                      \
  }                                                                           \

#define update_logical_flags_reg(ireg)  sh4_update_nz(reg_##ireg)

/* Load the C flag into T */
#define sh4_c_to_t()                                                          \
  sh4_load_reg_n(reg_s1, REG_C_FLAG);                                         \
  sh4_shlr(reg_s1)                                                            \

/* Load !C into T */
#define sh4_notc_to_t()                                                       \
  sh4_load_reg_n(reg_r0, REG_C_FLAG);                                         \
  sh4_xor_r0(1);                                                              \
  sh4_shlr(reg_r0)                                                            \

/* d = d + s (+ carry) with flags */
#define sh4_add_flags(d, s, with_carry)                                       \
  if (check_generate_c_flag || check_generate_v_flag || with_carry)           \
  {                                                                           \
    if (check_generate_v_flag) { sh4_mov(reg_s2, d); }                        \
    if (with_carry) { sh4_c_to_t(); } else { sh4_clrt(); }                    \
    sh4_addc(d, s);                                                           \
    if (check_generate_c_flag) { sh4_store_t_flag(REG_C_FLAG); }              \
    if (check_generate_v_flag)                                                \
    {                                                                         \
      /* V = ((a ^ res) & (b ^ res)) >> 31 */                                 \
      sh4_xor(reg_s2, d);                                                     \
      sh4_mov(reg_s3, s);                                                     \
      sh4_xor(reg_s3, d);                                                     \
      sh4_and(reg_s2, reg_s3);                                                \
      sh4_rotl(reg_s2);                                                       \
      sh4_mov(reg_r0, reg_s2);                                                \
      sh4_and_r0(1);                                                          \
      sh4_store_reg_n(reg_r0, REG_V_FLAG);                                    \
    }                                                                         \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    sh4_add(d, s);                                                            \
  }                                                                           \
  sh4_update_nz(d)                                                            \

/* d = d - s (- !carry) with flags (ARM C = no borrow) */
#define sh4_sub_flags(d, s, with_carry)                                       \
  if (check_generate_c_flag || check_generate_v_flag || with_carry)           \
  {                                                                           \
    if (check_generate_v_flag) { sh4_mov(reg_s2, d); }                        \
    if (with_carry) { sh4_notc_to_t(); } else { sh4_clrt(); }                 \
    sh4_subc(d, s);                                                           \
    if (check_generate_c_flag) { sh4_store_not_t_flag(REG_C_FLAG); }          \
    if (check_generate_v_flag)                                                \
    {                                                                         \
      /* V = ((a ^ b) & (a ^ res)) >> 31 */                                   \
      sh4_mov(reg_s3, reg_s2);                                                \
      sh4_xor(reg_s3, s);                                                     \
      sh4_xor(reg_s2, d);                                                     \
      sh4_and(reg_s2, reg_s3);                                                \
      sh4_rotl(reg_s2);                                                       \
      sh4_mov(reg_r0, reg_s2);                                                \
      sh4_and_r0(1);                                                          \
      sh4_store_reg_n(reg_r0, REG_V_FLAG);                                    \
    }                                                                         \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    sh4_sub(d, s);                                                            \
  }                                                                           \
  sh4_update_nz(d)                                                            \

/* ------------------------------------------------------------------ */
/* Shifter operands                                                    */

#define get_shift_imm()                                                       \
  u32 shift = (opcode >> 7) & 0x1F                                            \

#define generate_load_reg_pc(ireg, reg_index, pc_offset)                      \
  if(reg_index == 15)                                                         \
  {                                                                           \
    generate_load_pc(ireg, pc + pc_offset);                                   \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    generate_load_reg(ireg, reg_index);                                       \
  }                                                                           \

/* Register-specified shifts: C helper, a0 = value, a1 = amount (8 bits),
   a2 = kind (0 lsl, 1 lsr, 2 asr, 3 ror) | 4 if the C flag is wanted */
#define generate_shift_reg_common(ireg, kind)                                 \
  generate_load_reg_pc(a0, rm, 12);                                           \
  generate_load_reg(a1, ((opcode >> 8) & 0x0F));                              \
  sh4_mov_imm(reg_a2, (kind));                                                \
  generate_c_function_call(sh4_shift_reg);                                    \
  generate_mov(ireg, a0)                                                      \

#define generate_shift_reg(ireg, name, flags_op)                              \
  generate_shift_reg_common(ireg, sh4_shift_kind_##name | sh4_shift_c_##flags_op) \

#define sh4_shift_kind_lsl 0
#define sh4_shift_kind_lsr 1
#define sh4_shift_kind_asr 2
#define sh4_shift_kind_ror 3
#define sh4_shift_c_flags 4
#define sh4_shift_c_no_flags 0

#define generate_rrx(ireg)                                                    \
  sh4_c_to_t();                                                               \
  sh4_rotcr(reg_##ireg)                                                       \

#define generate_rrx_flags(ireg)                                              \
  sh4_c_to_t();                                                               \
  sh4_rotcr(reg_##ireg);                                                      \
  sh4_store_t_flag(REG_C_FLAG)                                                \

#define generate_shift_imm_lsl_no_flags(ireg)                                 \
  generate_load_reg_pc(ireg, rm, 8);                                          \
  if(shift != 0)                                                              \
  {                                                                           \
    generate_shift_left(ireg, shift);                                         \
  }                                                                           \

#define generate_shift_imm_lsr_no_flags(ireg)                                 \
  if(shift != 0)                                                              \
  {                                                                           \
    generate_load_reg_pc(ireg, rm, 8);                                        \
    generate_shift_right(ireg, shift);                                        \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    generate_load_imm(ireg, 0);                                               \
  }                                                                           \

#define generate_shift_imm_asr_no_flags(ireg)                                 \
  generate_load_reg_pc(ireg, rm, 8);                                          \
  if(shift != 0)                                                              \
  {                                                                           \
    generate_shift_right_arithmetic(ireg, shift);                             \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    generate_shift_right_arithmetic(ireg, 31);                                \
  }                                                                           \

#define generate_shift_imm_ror_no_flags(ireg)                                 \
  generate_load_reg_pc(ireg, rm, 8);                                          \
  if(shift != 0)                                                              \
  {                                                                           \
    generate_rotate_right(ireg, shift);                                       \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    generate_rrx(ireg);                                                       \
  }                                                                           \

/* With C: shift by n - 1, then by one more with T = bit shifted out */
#define generate_shift_imm_lsl_flags(ireg)                                    \
  generate_load_reg_pc(ireg, rm, 8);                                          \
  if(shift != 0)                                                              \
  {                                                                           \
    generate_shift_left(ireg, shift - 1);                                     \
    sh4_shll(reg_##ireg);                                                     \
    sh4_store_t_flag(REG_C_FLAG);                                             \
  }                                                                           \

#define generate_shift_imm_lsr_flags(ireg)                                    \
  generate_load_reg_pc(ireg, rm, 8);                                          \
  if(shift != 0)                                                              \
  {                                                                           \
    generate_shift_right(ireg, shift - 1);                                    \
    sh4_shlr(reg_##ireg);                                                     \
    sh4_store_t_flag(REG_C_FLAG);                                             \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    /* LSR #32: C = bit 31, result 0 */                                       \
    sh4_shll(reg_##ireg);                                                     \
    sh4_store_t_flag(REG_C_FLAG);                                             \
    sh4_mov_imm(reg_##ireg, 0);                                               \
  }                                                                           \

#define generate_shift_imm_asr_flags(ireg)                                    \
  generate_load_reg_pc(ireg, rm, 8);                                          \
  if(shift != 0)                                                              \
  {                                                                           \
    generate_shift_right_arithmetic(ireg, shift - 1);                         \
    sh4_shar(reg_##ireg);                                                     \
    sh4_store_t_flag(REG_C_FLAG);                                             \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    /* ASR #32: C = bit 31, result = sign */                                  \
    generate_shift_right_arithmetic(ireg, 31);                                \
    sh4_mov(reg_r0, reg_##ireg);                                              \
    sh4_and_r0(1);                                                            \
    sh4_store_reg_n(reg_r0, REG_C_FLAG);                                      \
  }                                                                           \

#define generate_shift_imm_ror_flags(ireg)                                    \
  generate_load_reg_pc(ireg, rm, 8);                                          \
  if(shift != 0)                                                              \
  {                                                                           \
    generate_rotate_right(ireg, shift);                                       \
    sh4_mov(reg_s1, reg_##ireg);                                              \
    sh4_shll(reg_s1);                                                         \
    sh4_store_t_flag(REG_C_FLAG);                                             \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    generate_rrx_flags(ireg);                                                 \
  }                                                                           \

#define generate_shift_imm(ireg, name, flags_op)                              \
  get_shift_imm();                                                            \
  generate_shift_imm_##name##_##flags_op(ireg)                                \

#define generate_load_rm_sh(flags_op)                                         \
  switch((opcode >> 4) & 0x07)                                                \
  {                                                                           \
    case 0x0: { generate_shift_imm(a0, lsl, flags_op); break; }               \
    case 0x1: { generate_shift_reg(a0, lsl, flags_op); break; }               \
    case 0x2: { generate_shift_imm(a0, lsr, flags_op); break; }               \
    case 0x3: { generate_shift_reg(a0, lsr, flags_op); break; }               \
    case 0x4: { generate_shift_imm(a0, asr, flags_op); break; }               \
    case 0x5: { generate_shift_reg(a0, asr, flags_op); break; }               \
    case 0x6: { generate_shift_imm(a0, ror, flags_op); break; }               \
    case 0x7: { generate_shift_reg(a0, ror, flags_op); break; }               \
  }                                                                           \

#define generate_load_offset_sh()                                             \
  switch((opcode >> 5) & 0x03)                                                \
  {                                                                           \
    case 0x0: { generate_shift_imm(a1, lsl, no_flags); break; }               \
    case 0x1: { generate_shift_imm(a1, lsr, no_flags); break; }               \
    case 0x2: { generate_shift_imm(a1, asr, no_flags); break; }               \
    case 0x3: { generate_shift_imm(a1, ror, no_flags); break; }               \
  }                                                                           \

#define collapse_flags(ireg, tmpreg)                                          \
  generate_load_reg(ireg, REG_V_FLAG);                                        \
  generate_load_reg(tmpreg, REG_C_FLAG);                                      \
  generate_shift_left(tmpreg, 1);                                             \
  generate_or(ireg, tmpreg);                                                  \
  generate_load_reg(tmpreg, REG_Z_FLAG);                                      \
  generate_shift_left(tmpreg, 2);                                             \
  generate_or(ireg, tmpreg);                                                  \
  generate_load_reg(tmpreg, REG_N_FLAG);                                      \
  generate_shift_left(tmpreg, 3);                                             \
  generate_or(ireg, tmpreg);                                                  \
  generate_load_reg(tmpreg, REG_CPSR);                                        \
  generate_shift_left(ireg, 28);                                              \
  sh4_extub(reg_##tmpreg, reg_##tmpreg);                                      \
  generate_or(ireg, tmpreg);                                                  \
  generate_store_reg(ireg, REG_CPSR);                                         \

#define extract_flags()                                                       \
  reg[REG_N_FLAG] = reg[REG_CPSR] >> 31;                                      \
  reg[REG_Z_FLAG] = (reg[REG_CPSR] >> 30) & 0x01;                             \
  reg[REG_C_FLAG] = (reg[REG_CPSR] >> 29) & 0x01;                             \
  reg[REG_V_FLAG] = (reg[REG_CPSR] >> 28) & 0x01;                             \

#define generate_store_reg_pc_no_flags(ireg, reg_index)                       \
  generate_store_reg(ireg, reg_index);                                        \
  if(reg_index == 15)                                                         \
  {                                                                           \
    generate_mov(a0, ireg);                                                   \
    generate_indirect_branch_arm();                                           \
  }                                                                           \

u32 function_cc execute_spsr_restore(u32 address)
{
  if(reg[CPU_MODE] != MODE_USER && reg[CPU_MODE] != MODE_SYSTEM)
  {
    reg[REG_CPSR] = REG_SPSR(reg[CPU_MODE]);
    extract_flags();
    set_cpu_mode(cpu_modes[reg[REG_CPSR] & 0xF]);

    if((io_registers[REG_IE] & io_registers[REG_IF]) &&
     io_registers[REG_IME] && ((reg[REG_CPSR] & 0x80) == 0))
    {
      REG_MODE(MODE_IRQ)[6] = reg[REG_PC] + 4;
      REG_SPSR(MODE_IRQ) = reg[REG_CPSR];
      reg[REG_CPSR] = 0xD2;
      address = 0x00000018;
      set_cpu_mode(MODE_IRQ);
    }

    if(reg[REG_CPSR] & 0x20)
      address |= 0x01;
  }

  return address;
}

/* (see arm_test_spsr_restore_check) */
#define arm_test_spsr_restore()                                               \
  generate_load_pc(arg0, (pc + 4));                                           \
  generate_c_function_call(execute_spsr_restore);                             \
  generate_indirect_branch_dual()                                             \

#define generate_store_reg_pc_flags(ireg, reg_index)                          \
  generate_store_reg(ireg, reg_index);                                        \
  if(reg_index == 15)                                                         \
  {                                                                           \
    generate_mov(arg0, ireg);                                                 \
    generate_c_function_call(execute_spsr_restore);                           \
    generate_indirect_branch_dual();                                          \
  }                                                                           \

/* ------------------------------------------------------------------ */
/* Conditions: skip the instruction when the condition is false        */

#define sh4_flag_test(flag)                                                   \
  sh4_load_reg_n(reg_s1, flag);                                               \
  sh4_tst(reg_s1, reg_s1)          /* T = (flag == 0) */                      \

#define generate_condition_eq(ireg) sh4_flag_test(REG_Z_FLAG); sh4_emit_skip_if_t(1)
#define generate_condition_ne(ireg) sh4_flag_test(REG_Z_FLAG); sh4_emit_skip_if_t(0)
#define generate_condition_cs(ireg) sh4_flag_test(REG_C_FLAG); sh4_emit_skip_if_t(1)
#define generate_condition_cc(ireg) sh4_flag_test(REG_C_FLAG); sh4_emit_skip_if_t(0)
#define generate_condition_mi(ireg) sh4_flag_test(REG_N_FLAG); sh4_emit_skip_if_t(1)
#define generate_condition_pl(ireg) sh4_flag_test(REG_N_FLAG); sh4_emit_skip_if_t(0)
#define generate_condition_vs(ireg) sh4_flag_test(REG_V_FLAG); sh4_emit_skip_if_t(1)
#define generate_condition_vc(ireg) sh4_flag_test(REG_V_FLAG); sh4_emit_skip_if_t(0)

/* s1 = !C | Z ; T = (s1 == 0) = HI */
#define sh4_cond_ls_value()                                                   \
  sh4_load_reg_n(reg_r0, REG_C_FLAG);                                         \
  sh4_xor_r0(1);                                                              \
  sh4_load_reg_n(reg_s1, REG_Z_FLAG);                                         \
  sh4_or(reg_r0, reg_s1);                                                     \
  sh4_tst(reg_r0, reg_r0)                                                     \

#define generate_condition_hi(ireg) sh4_cond_ls_value(); sh4_emit_skip_if_t(0)
#define generate_condition_ls(ireg) sh4_cond_ls_value(); sh4_emit_skip_if_t(1)

/* T = (N == V) */
#define sh4_cond_ge_value()                                                   \
  sh4_load_reg_n(reg_s1, REG_N_FLAG);                                         \
  sh4_load_reg_n(reg_s2, REG_V_FLAG);                                         \
  sh4_cmpeq(reg_s1, reg_s2)                                                   \

#define generate_condition_ge(ireg) sh4_cond_ge_value(); sh4_emit_skip_if_t(0)
#define generate_condition_lt(ireg) sh4_cond_ge_value(); sh4_emit_skip_if_t(1)

/* T = (Z == 0 && N == V) */
#define sh4_cond_gt_value()                                                   \
  sh4_load_reg_n(reg_s1, REG_N_FLAG);                                         \
  sh4_load_reg_n(reg_s2, REG_V_FLAG);                                         \
  sh4_xor(reg_s1, reg_s2);                                                    \
  sh4_load_reg_n(reg_s2, REG_Z_FLAG);                                         \
  sh4_or(reg_s1, reg_s2);                                                     \
  sh4_tst(reg_s1, reg_s1)                                                     \

#define generate_condition_gt(ireg) sh4_cond_gt_value(); sh4_emit_skip_if_t(0)
#define generate_condition_le(ireg) sh4_cond_gt_value(); sh4_emit_skip_if_t(1)

#define generate_condition(ireg)                                              \
  switch(condition)                                                           \
  {                                                                           \
    case 0x0: generate_condition_eq(ireg); break;                             \
    case 0x1: generate_condition_ne(ireg); break;                             \
    case 0x2: generate_condition_cs(ireg); break;                             \
    case 0x3: generate_condition_cc(ireg); break;                             \
    case 0x4: generate_condition_mi(ireg); break;                             \
    case 0x5: generate_condition_pl(ireg); break;                             \
    case 0x6: generate_condition_vs(ireg); break;                             \
    case 0x7: generate_condition_vc(ireg); break;                             \
    case 0x8: generate_condition_hi(ireg); break;                             \
    case 0x9: generate_condition_ls(ireg); break;                             \
    case 0xA: generate_condition_ge(ireg); break;                             \
    case 0xB: generate_condition_lt(ireg); break;                             \
    case 0xC: generate_condition_gt(ireg); break;                             \
    case 0xD: generate_condition_le(ireg); break;                             \
    case 0xE: break;                                                          \
    case 0xF: break;                                                          \
  }                                                                           \

#define generate_branch()                                                     \
{                                                                             \
  if(condition == 0x0E)                                                       \
  {                                                                           \
    generate_branch_cycle_update(                                             \
     block_exits[block_exit_position].branch_source,                          \
     block_exits[block_exit_position].branch_target);                         \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    generate_branch_no_cycle_update(                                          \
     block_exits[block_exit_position].branch_source,                          \
     block_exits[block_exit_position].branch_target);                         \
  }                                                                           \
  block_exit_position++;                                                      \
}                                                                             \

/* ------------------------------------------------------------------ */
/* Data processing                                                     */

#define arm_data_proc_reg_flags()                                             \
  arm_decode_data_proc_reg(opcode);                                           \
  if(flag_status & 0x02)                                                      \
  {                                                                           \
    generate_load_rm_sh(flags)                                                \
  }                                                                           \
  else                                                                        \
  {                                                                           \
    generate_load_rm_sh(no_flags);                                            \
  }                                                                           \

#define arm_data_proc_reg()                                                   \
  arm_decode_data_proc_reg(opcode);                                           \
  generate_load_rm_sh(no_flags)                                               \

#define arm_data_proc_imm()                                                   \
  arm_decode_data_proc_imm(opcode);                                           \
  ror(imm, imm, imm_ror);                                                     \
  generate_load_imm(a0, imm)                                                  \

#define arm_data_proc_imm_flags()                                             \
  arm_decode_data_proc_imm(opcode);                                           \
  if((flag_status & 0x02) && (imm_ror != 0))                                  \
  {                                                                           \
    /* Generate carry flag from integer rotation */                           \
    generate_load_imm(a0, ((imm >> (imm_ror - 1)) & 0x01));                   \
    generate_store_reg(a0, REG_C_FLAG);                                       \
  }                                                                           \
  ror(imm, imm, imm_ror);                                                     \
  generate_load_imm(a0, imm)                                                  \

#define arm_data_proc(name, type, flags_op)                                   \
{                                                                             \
  arm_data_proc_##type();                                                     \
  generate_load_reg_pc(a1, rn, arm_data_proc_rn_pc());                        \
  arm_data_proc_##name(rd, generate_store_reg_pc_##flags_op);                 \
}                                                                             \

#define arm_data_proc_test(name, type)                                        \
{                                                                             \
  arm_data_proc_##type();                                                     \
  generate_load_reg_pc(a1, rn, arm_data_proc_rn_pc());                        \
  arm_data_proc_test_##name();                                                \
}                                                                             \

#define arm_data_proc_unary(name, type, flags_op)                             \
{                                                                             \
  arm_data_proc_##type();                                                     \
  arm_data_proc_unary_##name(rd, generate_store_reg_pc_##flags_op);           \
}                                                                             \

#define arm_data_proc_mov(type)                                               \
{                                                                             \
  arm_data_proc_##type();                                                     \
  generate_store_reg_pc_no_flags(a0, rd);                                     \
}                                                                             \

/* Operand order: a0 = shifter operand (op2), a1 = rn */

#define arm_data_proc_and(rd, storefnc)                                       \
  generate_and(a0, a1);                                                       \
  storefnc(a0, rd);

#define arm_data_proc_ands(rd, storefnc)                                      \
  generate_and(a0, a1);                                                       \
  update_logical_flags_reg(a0);                                               \
  storefnc(a0, rd);

#define arm_data_proc_eor(rd, storefnc)                                       \
  generate_xor(a0, a1);                                                       \
  storefnc(a0, rd);

#define arm_data_proc_eors(rd, storefnc)                                      \
  generate_xor(a0, a1);                                                       \
  update_logical_flags_reg(a0);                                               \
  storefnc(a0, rd);

#define arm_data_proc_orr(rd, storefnc)                                       \
  generate_or(a0, a1);                                                        \
  storefnc(a0, rd);

#define arm_data_proc_orrs(rd, storefnc)                                      \
  generate_or(a0, a1);                                                        \
  update_logical_flags_reg(a0);                                               \
  storefnc(a0, rd);

#define arm_data_proc_bic(rd, storefnc)                                       \
  generate_not(a0);                                                           \
  generate_and(a0, a1);                                                       \
  storefnc(a0, rd);

#define arm_data_proc_bics(rd, storefnc)                                      \
  generate_not(a0);                                                           \
  generate_and(a0, a1);                                                       \
  update_logical_flags_reg(a0);                                               \
  storefnc(a0, rd);

#define arm_data_proc_add(rd, storefnc)                                       \
  generate_add(a0, a1);                                                       \
  storefnc(a0, rd);

#define arm_data_proc_adds(rd, storefnc)                                      \
  sh4_add_flags(reg_a0, reg_a1, 0);                                           \
  storefnc(a0, rd);

#define arm_data_proc_adc(rd, storefnc)                                       \
  sh4_c_to_t();                                                               \
  sh4_addc(reg_a0, reg_a1);                                                   \
  storefnc(a0, rd);

#define arm_data_proc_adcs(rd, storefnc)                                      \
  sh4_add_flags(reg_a0, reg_a1, 1);                                           \
  storefnc(a0, rd);

/* sub: rn - op2 = a1 - a0 */
#define arm_data_proc_sub(rd, storefnc)                                       \
  generate_sub(a1, a0);                                                       \
  storefnc(a1, rd);

#define arm_data_proc_subs(rd, storefnc)                                      \
  sh4_sub_flags(reg_a1, reg_a0, 0);                                           \
  storefnc(a1, rd);

#define arm_data_proc_rsb(rd, storefnc)                                       \
  generate_sub(a0, a1);                                                       \
  storefnc(a0, rd);

#define arm_data_proc_rsbs(rd, storefnc)                                      \
  sh4_sub_flags(reg_a0, reg_a1, 0);                                           \
  storefnc(a0, rd);

#define arm_data_proc_sbc(rd, storefnc)                                       \
  sh4_notc_to_t();                                                            \
  sh4_subc(reg_a1, reg_a0);                                                   \
  storefnc(a1, rd);

#define arm_data_proc_sbcs(rd, storefnc)                                      \
  sh4_sub_flags(reg_a1, reg_a0, 1);                                           \
  storefnc(a1, rd);

#define arm_data_proc_rsc(rd, storefnc)                                       \
  sh4_notc_to_t();                                                            \
  sh4_subc(reg_a0, reg_a1);                                                   \
  storefnc(a0, rd);

#define arm_data_proc_rscs(rd, storefnc)                                      \
  sh4_sub_flags(reg_a0, reg_a1, 1);                                           \
  storefnc(a0, rd);

#define arm_data_proc_mul(rd, storefnc)                                       \
  generate_multiply(a1);                                                      \
  storefnc(a0, rd);

#define arm_data_proc_muls(rd, storefnc)                                      \
  generate_multiply(a1);                                                      \
  update_logical_flags_reg(a0);                                               \
  storefnc(a0, rd);

#define arm_data_proc_test_cmp()                                              \
  sh4_sub_flags(reg_a1, reg_a0, 0)

#define arm_data_proc_test_cmn()                                              \
  sh4_add_flags(reg_a1, reg_a0, 0)

#define arm_data_proc_test_tst()                                              \
  generate_and(a0, a1);                                                       \
  update_logical_flags_reg(a0)

#define arm_data_proc_test_teq()                                              \
  generate_xor(a0, a1);                                                       \
  update_logical_flags_reg(a0)

#define arm_data_proc_unary_mov(rd, storefnc)                                 \
  storefnc(a0, rd);

#define arm_data_proc_unary_movs(rd, storefnc)                                \
  update_logical_flags_reg(a0);                                               \
  arm_data_proc_unary_mov(rd, storefnc);

#define arm_data_proc_unary_mvn(rd, storefnc)                                 \
  generate_not(a0);                                                           \
  storefnc(a0, rd);

#define arm_data_proc_unary_mvns(rd, storefnc)                                \
  generate_not(a0);                                                           \
  update_logical_flags_reg(a0);                                               \
  storefnc(a0, rd);

/* neg: 0 - a0 */
#define arm_data_proc_unary_neg(rd, storefnc)                                 \
  sh4_mov_imm(reg_a1, 0);                                                     \
  arm_data_proc_subs(rd, storefnc)

/* ------------------------------------------------------------------ */
/* Multiply                                                            */

#define arm_multiply_flags_yes()                                              \
  update_logical_flags_reg(a0)

#define arm_multiply_flags_no(_dest)                                          \

#define arm_multiply_add_no()                                                 \

#define arm_multiply_add_yes()                                                \
  generate_load_reg(a1, rn);                                                  \
  generate_add(a0, a1)                                                        \

#define arm_multiply(add_op, flags)                                           \
{                                                                             \
  arm_decode_multiply();                                                      \
  generate_load_reg(a0, rm);                                                  \
  generate_load_reg(a1, rs);                                                  \
  generate_multiply(a1);                                                      \
  arm_multiply_add_##add_op();                                                \
  arm_multiply_flags_##flags();                                               \
  generate_store_reg(a0, rd);                                                 \
}                                                                             \

#define arm_multiply_long_flags_yes()                                         \
  if (check_generate_n_flag)                                                  \
  {                                                                           \
    sh4_mov(reg_s1, reg_a1);                                                  \
    sh4_rotl(reg_s1);                                                         \
    sh4_mov(reg_r0, reg_s1);                                                  \
    sh4_and_r0(1);                                                            \
    sh4_store_reg_n(reg_r0, REG_N_FLAG);                                      \
  }                                                                           \
  if (check_generate_z_flag)                                                  \
  {                                                                           \
    sh4_mov(reg_s1, reg_a1);                                                  \
    sh4_or(reg_s1, reg_a0);                                                   \
    sh4_tst(reg_s1, reg_s1);                                                  \
    sh4_store_t_flag(REG_Z_FLAG);                                             \
  }                                                                           \

#define arm_multiply_long_flags_no(_dest)                                     \

#define arm_multiply_long_add_yes(name)                                       \
  generate_load_reg(a2, rdlo);                                                \
  generate_load_reg(t0, rdhi);                                                \
  generate_multiply_##name(a1, a2, t0)                                        \

#define arm_multiply_long_add_no(name)                                        \
  generate_multiply_##name(a1)                                                \

#define arm_multiply_long(name, add_op, flags)                                \
{                                                                             \
  arm_decode_multiply_long();                                                 \
  generate_load_reg(a0, rm);                                                  \
  generate_load_reg(a1, rs);                                                  \
  arm_multiply_long_add_##add_op(name);                                       \
  generate_store_reg(a0, rdlo);                                               \
  generate_store_reg(a1, rdhi);                                               \
  arm_multiply_long_flags_##flags();                                          \
}                                                                             \

/* ------------------------------------------------------------------ */
/* PSR transfers                                                       */

#define execute_read_cpsr(oreg)                                               \
  collapse_flags(oreg, a2)

#define execute_read_spsr(oreg)                                               \
  collapse_flags(oreg, a2);                                                   \
  generate_load_reg(oreg, CPU_MODE);                                          \
  generate_and_imm(oreg, 0xF);                                                \
  generate_shift_left(oreg, 2);                                               \
  sh4_load_imm(reg_s2, (u32)(uintptr_t)spsr);                                 \
  sh4_add(reg_##oreg, reg_s2);                                                \
  sh4_movl_ld(reg_##oreg, reg_##oreg)                                         \

#define arm_psr_read(op_type, psr_reg)                                        \
  execute_read_##psr_reg(rv);                                                 \
  generate_store_reg(rv, rd)                                                  \

// Does mode-change magic (including IRQ checks)
u32 execute_store_cpsr_body()
{
  set_cpu_mode(cpu_modes[reg[REG_CPSR] & 0xF]);
  if((io_registers[REG_IE] & io_registers[REG_IF]) &&
      io_registers[REG_IME] && ((reg[REG_CPSR] & 0x80) == 0))
  {
    REG_MODE(MODE_IRQ)[6] = reg[REG_PC] + 4;
    REG_SPSR(MODE_IRQ) = reg[REG_CPSR];
    reg[REG_CPSR] = (reg[REG_CPSR] & 0xFFFFFF00) | 0xD2;
    set_cpu_mode(MODE_IRQ);
    return 0x00000018;
  }

  return 0;
}

/* (C version of the x86 asm stub) returns a new PC, or 0 */
u32 function_cc execute_store_cpsr(u32 new_cpsr, u32 user_mask, u32 sys_mask)
{
  u32 store_mask = (reg[CPU_MODE] & 0x10) ? sys_mask : user_mask;
  u32 ret = 0;
  reg[REG_CPSR] = (new_cpsr & store_mask) | (reg[REG_CPSR] & ~store_mask);
  if (store_mask & 0xFF)
    ret = execute_store_cpsr_body();
  extract_flags();
  return ret;
}

#define arm_psr_load_new_reg()                                                \
  generate_load_reg(a0, rm)                                                   \

#define arm_psr_load_new_imm()                                                \
  ror(imm, imm, imm_ror);                                                     \
  generate_load_imm(a0, imm)                                                  \

#define execute_store_cpsr()                                                  \
{                                                                             \
  u8 *_skip;                                                                  \
  generate_load_imm(a1, cpsr_masks[psr_pfield][0]);                           \
  generate_load_imm(a2, cpsr_masks[psr_pfield][1]);                           \
  generate_store_reg_i32(pc, REG_PC);                                         \
  sh4_emit_call(SH4FN_execute_store_cpsr);                                    \
  sh4_tst(reg_r0, reg_r0);                                                    \
  _skip = translation_ptr;                                                    \
  sh4_bt(0);                                                                  \
  sh4_mov(reg_a0, reg_r0);                                                    \
  sh4_emit_jump(SH4FN_sh4_indirect_branch_arm);                               \
  sh4_patch_short(_skip, translation_ptr);                                    \
}                                                                             \

/* REG_SPSR(reg[CPU_MODE]) = (new_spsr & store_mask) | (old_spsr & (~store_mask))*/
#define execute_store_spsr()                                                  \
  generate_load_reg(a2, CPU_MODE);                                            \
  generate_and_imm(a2, 0xF);                                                  \
  generate_shift_left(a2, 2);                                                 \
  sh4_load_imm(reg_s2, (u32)(uintptr_t)spsr);                                 \
  sh4_add(reg_a2, reg_s2);                                                    \
  sh4_movl_ld(reg_a1, reg_a2);                                                \
  generate_and_imm(a0,  spsr_masks[psr_pfield]);                              \
  generate_and_imm(a1, ~spsr_masks[psr_pfield]);                              \
  generate_or(a0, a1);                                                        \
  sh4_movl_st(reg_a2, reg_a0)                                                 \

#define arm_psr_store(op_type, psr_reg)                                       \
  arm_psr_load_new_##op_type();                                               \
  execute_store_##psr_reg();                                                  \

#define arm_psr(op_type, transfer_type, psr_reg)                              \
{                                                                             \
  arm_decode_psr_##op_type(opcode);                                           \
  arm_psr_##transfer_type(op_type, psr_reg);                                  \
}                                                                             \

/* ------------------------------------------------------------------ */
/* Memory                                                              */

#define arm_access_memory_load(mem_type)                                      \
  cycle_count += 2;                                                           \
  generate_fast_load(mem_type, pc);                                           \
  generate_store_reg_pc_no_flags(rv, rd)                                      \

/* the value is read before the address writeback (str r0, [r0, #4]!) */
#define arm_access_memory_pre_store()                                         \
  generate_load_reg_pc(t0, ((opcode >> 12) & 0x0F), 12)                       \

#define arm_access_memory_pre_load()                                          \

#define arm_access_memory_store(mem_type)                                     \
  cycle_count++;                                                              \
  generate_mov(a1, t0);                                                       \
  generate_fast_store(mem_type, generate_store_reg_i32(pc + 4, REG_PC))       \

#define no_op                                                                 \

#define arm_access_memory_writeback_yes(off_op)                               \
  reg[rn] = address off_op                                                    \

#define arm_access_memory_writeback_no(off_op)                                \

#define load_reg_op reg[rd]                                                   \

#define store_reg_op reg_op                                                   \

#define arm_access_memory_adjust_op_up      add
#define arm_access_memory_adjust_op_down    sub
#define arm_access_memory_reverse_op_up     sub
#define arm_access_memory_reverse_op_down   add

#define arm_access_memory_reg_pre(adjust_dir_op, reverse_dir_op)              \
  generate_load_reg_pc(a0, rn, 8);                                            \
  generate_##adjust_dir_op(a0, a1)                                            \

#define arm_access_memory_reg_pre_wb(adjust_dir_op, reverse_dir_op)           \
  arm_access_memory_reg_pre(adjust_dir_op, reverse_dir_op);                   \
  generate_store_reg(a0, rn)                                                  \

#define arm_access_memory_reg_post(adjust_dir_op, reverse_dir_op)             \
  generate_load_reg(a0, rn);                                                  \
  generate_##adjust_dir_op(a0, a1);                                           \
  generate_store_reg(a0, rn);                                                 \
  generate_##reverse_dir_op(a0, a1)                                           \

#define arm_access_memory_imm_pre(adjust_dir_op, reverse_dir_op)              \
  generate_load_reg_pc(a0, rn, 8);                                            \
  generate_##adjust_dir_op##_imm(a0, offset)                                  \

#define arm_access_memory_imm_pre_wb(adjust_dir_op, reverse_dir_op)           \
  arm_access_memory_imm_pre(adjust_dir_op, reverse_dir_op);                   \
  generate_store_reg(a0, rn)                                                  \

#define arm_access_memory_imm_post(adjust_dir_op, reverse_dir_op)             \
  generate_load_reg(a0, rn);                                                  \
  generate_##adjust_dir_op##_imm(a0, offset);                                 \
  generate_store_reg(a0, rn);                                                 \
  generate_##reverse_dir_op##_imm(a0, offset)                                 \

#define arm_data_trans_reg(adjust_op, adjust_dir_op, reverse_dir_op)          \
  arm_decode_data_trans_reg();                                                \
  generate_load_offset_sh();                                                  \
  arm_access_memory_reg_##adjust_op(adjust_dir_op, reverse_dir_op)            \

#define arm_data_trans_imm(adjust_op, adjust_dir_op, reverse_dir_op)          \
  arm_decode_data_trans_imm();                                                \
  arm_access_memory_imm_##adjust_op(adjust_dir_op, reverse_dir_op)            \

#define arm_data_trans_half_reg(adjust_op, adjust_dir_op, reverse_dir_op)     \
  arm_decode_half_trans_r();                                                  \
  generate_load_reg(a1, rm);                                                  \
  arm_access_memory_reg_##adjust_op(adjust_dir_op, reverse_dir_op)            \

#define arm_data_trans_half_imm(adjust_op, adjust_dir_op, reverse_dir_op)     \
  arm_decode_half_trans_of();                                                 \
  arm_access_memory_imm_##adjust_op(adjust_dir_op, reverse_dir_op)            \

#define arm_access_memory(access_type, direction, adjust_op, mem_type,        \
 offset_type)                                                                 \
{                                                                             \
  arm_access_memory_pre_##access_type();                                      \
  arm_data_trans_##offset_type(adjust_op,                                     \
   arm_access_memory_adjust_op_##direction,                                   \
   arm_access_memory_reverse_op_##direction);                                 \
                                                                              \
  arm_access_memory_##access_type(mem_type);                                  \
}                                                                             \

#define word_bit_count(word)                                                  \
  (bit_count[word >> 8] + bit_count[word & 0xFF])                             \

#define arm_block_memory_load()                                               \
  generate_fast_load(u32, pc);                                                \
  generate_store_reg(rv, i)                                                   \

#define arm_block_memory_store()                                              \
  generate_load_reg_pc(a1, i, 8);                                             \
  generate_fast_store(aligned_u32, )                                          \

#define arm_block_memory_fast_load(writeback_type)                            \
{                                                                             \
  u32 _n = word_bit_count(reg_list), _off = 0, _j;                            \
  if (_n)                                                                     \
  {                                                                           \
    sh4_block_fast_check(_n, sh4_block_table_read);                           \
    for (_j = 0; _j < 16; _j++)                                               \
      if ((reg_list >> _j) & 1)                                               \
      {                                                                       \
        sh4_movl_ld_disp(reg_rv, reg_s1, _off);                               \
        generate_store_reg(rv, _j);                                           \
        _off += 4;                                                            \
      }                                                                       \
    sh4_block_fast_end_fast();                                                \
  }                                                                           \
}                                                                             \

/* stores: only when the base register is not stored (writeback order) */
#define arm_block_memory_fast_store(writeback_type)                           \
{                                                                             \
  u32 _n = word_bit_count(reg_list), _off = 0, _j, _left;                     \
  if (_n && !((reg_list >> rn) & 1))                                          \
  {                                                                           \
    sh4_block_fast_check(_n, sh4_block_table_write);                          \
    sh4_block_fast_tag_check(_n);                                             \
    _left = _n;                                                               \
    for (_j = 0; _j < 16; _j++)                                               \
      if ((reg_list >> _j) & 1)                                               \
      {                                                                       \
        _left--;                                                              \
        if (_j == 15)                                                         \
        {                                                                     \
          generate_load_pc(a1, pc + (_left ? 8 : 12));                        \
        }                                                                     \
        else                                                                  \
        {                                                                     \
          generate_load_reg(a1, _j);                                          \
        }                                                                     \
        sh4_movl_st_disp(reg_s1, reg_a1, _off);                               \
        _off += 4;                                                            \
      }                                                                       \
    arm_block_memory_writeback_post_store(writeback_type);                    \
    sh4_block_fast_end_fast();                                                \
  }                                                                           \
}                                                                             \

#define arm_block_memory_final_load(writeback_type)                           \
  arm_block_memory_load()                                                     \

#define arm_block_memory_final_store(writeback_type)                          \
  generate_load_reg_pc(a1, i, 12);                                            \
  arm_block_memory_writeback_post_store(writeback_type);                      \
  generate_fast_store(u32, generate_store_reg_i32(pc + 4, REG_PC))            \

#define arm_block_memory_adjust_pc_store()                                    \

#define arm_block_memory_adjust_pc_load()                                     \
  if(reg_list & 0x8000)                                                       \
  {                                                                           \
    generate_indirect_branch_arm();                                           \
  }                                                                           \

#define arm_block_memory_offset_down_a()                                      \
  generate_add_imm(a0, -((word_bit_count(reg_list) * 4) - 4))                 \

#define arm_block_memory_offset_down_b()                                      \
  generate_add_imm(a0, -(word_bit_count(reg_list) * 4))                       \

#define arm_block_memory_offset_no()                                          \

#define arm_block_memory_offset_up()                                          \
  generate_add_imm(a0, 4)                                                     \

#define arm_block_memory_writeback_down()                                     \
  generate_load_reg(a2, rn);                                                  \
  generate_add_imm(a2, -(word_bit_count(reg_list) * 4));                      \
  generate_store_reg(a2, rn)                                                  \

#define arm_block_memory_writeback_up()                                       \
  generate_load_reg(a2, rn);                                                  \
  generate_add_imm(a2, (word_bit_count(reg_list) * 4));                       \
  generate_store_reg(a2, rn)                                                  \

#define arm_block_memory_writeback_no()

// Only emit writeback if the register is not in the list

#define arm_block_memory_writeback_pre_load(writeback_type)                   \
  if(!((reg_list >> rn) & 0x01))                                              \
  {                                                                           \
    arm_block_memory_writeback_##writeback_type();                            \
  }                                                                           \

#define arm_block_memory_writeback_pre_store(writeback_type)                  \

#define arm_block_memory_writeback_post_store(writeback_type)                 \
  arm_block_memory_writeback_##writeback_type()                               \

/* Block transfers (LDM / STM, PUSH / POP): when all the words are in one
   page of plain memory, one check and then one SH4 load / store per
   register (s1 = host address of the first word).  Otherwise, or when the
   final word of a checked store holds translated code, the per-word path
   is used.  _sl / _ns: the branches to the per-word path. */
#define sh4_block_fast_check(nwords, table_load)                              \
  generate_load_reg(a0, REG_SAVE3);                                           \
  sh4_cmphs(reg_a0, sh4_fast_limit_reg);                                      \
  _sl[_ns++] = translation_ptr; sh4_bt(0);                                    \
  sh4_mov(reg_s3, reg_a0);                                                    \
  sh4_mov_imm(reg_s1, -15);                                                   \
  sh4_shld(reg_s3, reg_s1);                                                   \
  sh4_shll2(reg_s3);                                                          \
  sh4_mov(reg_s2, reg_a0);                                                    \
  sh4_add_imm(reg_s2, (nwords) * 4 - 4);                                      \
  sh4_shld(reg_s2, reg_s1);                                                   \
  sh4_shll2(reg_s2);                                                          \
  sh4_cmpeq(reg_s2, reg_s3);                                                  \
  _sl[_ns++] = translation_ptr; sh4_bf(0);                                    \
  sh4_mov(reg_r0, reg_s3);                                                    \
  table_load;                                                                 \
  sh4_movl_ld_r0(reg_s1, reg_s1);                                             \
  sh4_tst(reg_s1, reg_s1);                                                    \
  _sl[_ns++] = translation_ptr; sh4_bt(0);                                    \
  sh4_add(reg_s1, reg_a0)                                                     \

#define sh4_block_table_read   sh4_mov(reg_s1, sh4_fast_map_reg)
#define sh4_block_table_write                                                 \
  sh4_movl_ld_disp(reg_s1, reg_fn, SH4FN_write_tab * 4)

/* the last word of the run must not hold translated code */
#define sh4_block_fast_tag_check(nwords)                                      \
  sh4_mov(reg_r0, reg_s3);                                                    \
  sh4_movl_ld_disp(reg_s2, reg_fn, SH4FN_tag_tab * 4);                        \
  sh4_movl_ld_r0(reg_s2, reg_s2);                                             \
  sh4_add(reg_s2, reg_a0);                                                    \
  sh4_movl_ld_disp(reg_s2, reg_s2, ((nwords) - 1) * 4);                       \
  sh4_tst(reg_s2, reg_s2);                                                    \
  _sl[_ns++] = translation_ptr; sh4_bf(0)                                     \

#define sh4_block_fast_begin()                                                \
  u8 *_sl[5]; u8 *_bd = NULL; int _ns = 0, _k                                 \

#define sh4_block_fast_end_fast()                                             \
  _bd = translation_ptr; sh4_bra(0); sh4_nop();                               \
  for (_k = 0; _k < _ns; _k++)                                                \
    sh4_patch_short(_sl[_k], translation_ptr)                                 \

#define sh4_block_fast_join()                                                 \
  if (_bd) { sh4_patch_bra(_bd, translation_ptr); }                           \

#define arm_block_memory(access_type, offset_type, writeback_type, s_bit)     \
{                                                                             \
  arm_decode_block_trans();                                                   \
  u32 offset = 0;                                                             \
  u32 i;                                                                      \
                                                                              \
  generate_load_reg(a0, rn);                                                  \
  arm_block_memory_offset_##offset_type();                                    \
  generate_and_imm(a0, ~0x03);                                                \
  generate_store_reg(a0, REG_SAVE3);                                          \
  arm_block_memory_writeback_pre_##access_type(writeback_type);               \
                                                                              \
  sh4_block_fast_begin();                                                     \
  arm_block_memory_fast_##access_type(writeback_type);                        \
  for(i = 0; i < 16; i++)                                                     \
  {                                                                           \
    if((reg_list >> i) & 0x01)                                                \
    {                                                                         \
      cycle_count++;                                                          \
      generate_load_reg(a0, REG_SAVE3);                                       \
      generate_add_imm(a0, offset)                                            \
      if(reg_list & ~((2 << i) - 1))                                          \
      {                                                                       \
        arm_block_memory_##access_type();                                     \
        offset += 4;                                                          \
      }                                                                       \
      else                                                                    \
      {                                                                       \
        arm_block_memory_final_##access_type(writeback_type);                 \
      }                                                                       \
    }                                                                         \
  }                                                                           \
  sh4_block_fast_join();                                                      \
                                                                              \
  arm_block_memory_adjust_pc_##access_type();                                 \
}                                                                             \

/* (see arm_block_memory_s; ARM registers live in reg[] here) */
#define arm_block_memory_user()                                               \
  generate_load_imm(arg0, opcode);                                            \
  generate_load_imm(arg1, pc);                                                \
  generate_c_function_call(execute_arm_block_user)                            \

#define arm_swap(type)                                                        \
{                                                                             \
  arm_decode_swap();                                                          \
  cycle_count += 3;                                                           \
  generate_load_reg(a0, rn);                                                  \
  generate_load_pc(a1, pc);                                                   \
  generate_load_call(execute_load_##type);                                    \
  generate_store_reg(rv, REG_SAVE4);                                          \
  generate_load_reg(a0, rn);                                                  \
  generate_load_reg(a1, rm);                                                  \
  generate_load_reg(a2, REG_SAVE4);                                           \
  generate_store_reg(a2, rd);                                                 \
  generate_store_reg_i32(pc + 4, REG_PC);                                     \
  generate_function_call(execute_store_##type);                               \
}                                                                             \

/* ------------------------------------------------------------------ */
/* Thumb                                                               */

#define thumb_rn_op_reg(_rn)                                                  \
  generate_load_reg(a0, _rn)                                                  \

#define thumb_rn_op_imm(_imm)                                                 \
  generate_load_imm(a0, _imm)                                                 \

#define thumb_data_proc(type, name, rn_type, _rd, _rs, _rn)                   \
{                                                                             \
  thumb_decode_##type();                                                      \
  thumb_rn_op_##rn_type(_rn);                                                 \
  generate_load_reg(a1, _rs);                                                 \
  arm_data_proc_##name(_rd, generate_store_reg);                              \
}                                                                             \

#define thumb_data_proc_test(type, name, rn_type, _rs, _rn)                   \
{                                                                             \
  thumb_decode_##type();                                                      \
  thumb_rn_op_##rn_type(_rn);                                                 \
  generate_load_reg(a1, _rs);                                                 \
  arm_data_proc_test_##name();                                                \
}                                                                             \

#define thumb_data_proc_unary(type, name, rn_type, _rd, _rn)                  \
{                                                                             \
  thumb_decode_##type();                                                      \
  thumb_rn_op_##rn_type(_rn);                                                 \
  arm_data_proc_unary_##name(_rd, generate_store_reg);                        \
}                                                                             \

#define thumb_data_proc_mov(type, rn_type, _rd, _rn)                          \
{                                                                             \
  thumb_decode_##type();                                                      \
  thumb_rn_op_##rn_type(_rn);                                                 \
  generate_store_reg(a0, _rd);                                                \
}                                                                             \

#define generate_store_reg_pc_thumb(ireg, rd)                                 \
  generate_store_reg(ireg, rd);                                               \
  if(rd == 15)                                                                \
  {                                                                           \
    generate_mov(a0, ireg);                                                   \
    generate_indirect_branch_cycle_update(thumb);                             \
  }                                                                           \

#define thumb_data_proc_hi(name)                                              \
{                                                                             \
  thumb_decode_hireg_op();                                                    \
  generate_load_reg_pc(a0, rs, 4);                                            \
  generate_load_reg_pc(a1, rd, 4);                                            \
  arm_data_proc_##name(rd, generate_store_reg_pc_thumb);                      \
}                                                                             \

#define thumb_data_proc_test_hi(name)                                         \
{                                                                             \
  thumb_decode_hireg_op();                                                    \
  generate_load_reg_pc(a0, rs, 4);                                            \
  generate_load_reg_pc(a1, rd, 4);                                            \
  arm_data_proc_test_##name();                                                \
}                                                                             \

#define thumb_data_proc_unary_hi(name)                                        \
{                                                                             \
  thumb_decode_hireg_op();                                                    \
  generate_load_reg_pc(a0, rn, 4);                                            \
  arm_data_proc_unary_##name(rd, generate_store_reg_pc_thumb);                \
}                                                                             \

#define thumb_data_proc_mov_hi()                                              \
{                                                                             \
  thumb_decode_hireg_op();                                                    \
  generate_load_reg_pc(a0, rs, 4);                                            \
  generate_store_reg_pc_thumb(a0, rd);                                        \
}                                                                             \

#define thumb_load_pc(_rd)                                                    \
{                                                                             \
  thumb_decode_imm();                                                         \
  generate_load_pc(a0, (((pc & ~2) + 4) + (imm * 4)));                        \
  generate_store_reg(a0, _rd);                                                \
}                                                                             \

#define thumb_load_sp(_rd)                                                    \
{                                                                             \
  thumb_decode_imm();                                                         \
  generate_load_reg(a0, 13);                                                  \
  generate_add_imm(a0, (imm * 4));                                            \
  generate_store_reg(a0, _rd);                                                \
}                                                                             \

#define thumb_adjust_sp_up()                                                  \
  generate_add_imm(a0, imm * 4)                                               \

#define thumb_adjust_sp_down()                                                \
  generate_sub_imm(a0, imm * 4)                                               \

#define thumb_adjust_sp(direction)                                            \
{                                                                             \
  thumb_decode_add_sp();                                                      \
  generate_load_reg(a0, REG_SP);                                              \
  thumb_adjust_sp_##direction();                                              \
  generate_store_reg(a0, REG_SP);                                             \
}                                                                             \

/* Thumb shifts (N/Z/C) */

#define thumb_lsl_imm_op()                                                    \
  if (imm) {                                                                  \
    generate_shift_left(a0, imm - 1);                                         \
    sh4_shll(reg_a0);                                                         \
    sh4_store_t_flag(REG_C_FLAG);                                             \
  }                                                                           \
  update_logical_flags_reg(a0)                                                \

#define thumb_lsr_imm_op()                                                    \
  if (imm) {                                                                  \
    generate_shift_right(a0, imm - 1);                                        \
    sh4_shlr(reg_a0);                                                         \
    sh4_store_t_flag(REG_C_FLAG);                                             \
  } else {                                                                    \
    sh4_shll(reg_a0);                                                         \
    sh4_store_t_flag(REG_C_FLAG);                                             \
    sh4_mov_imm(reg_a0, 0);                                                   \
  }                                                                           \
  update_logical_flags_reg(a0)                                                \

#define thumb_asr_imm_op()                                                    \
  if (imm) {                                                                  \
    generate_shift_right_arithmetic(a0, imm - 1);                             \
    sh4_shar(reg_a0);                                                         \
    sh4_store_t_flag(REG_C_FLAG);                                             \
  } else {                                                                    \
    generate_shift_right_arithmetic(a0, 31);                                  \
    sh4_mov(reg_r0, reg_a0);                                                  \
    sh4_and_r0(1);                                                            \
    sh4_store_reg_n(reg_r0, REG_C_FLAG);                                      \
  }                                                                           \
  update_logical_flags_reg(a0)                                                \

#define thumb_ror_imm_op()                                                    \
  if (imm) {                                                                  \
    generate_rotate_right(a0, imm);                                           \
    sh4_mov(reg_s1, reg_a0);                                                  \
    sh4_shll(reg_s1);                                                         \
    sh4_store_t_flag(REG_C_FLAG);                                             \
  } else {                                                                    \
    generate_rrx_flags(a0);                                                   \
  }                                                                           \
  update_logical_flags_reg(a0)                                                \

#define generate_shift_load_operands_reg()                                    \
  generate_load_reg(a0, rd);                                                  \
  generate_load_reg(a1, rs)                                                   \

#define generate_shift_load_operands_imm()                                    \
  generate_load_reg(a0, rs);                                                  \
  generate_load_imm(a1, imm)                                                  \

#define thumb_shift_operation_imm(op_type)                                    \
  thumb_##op_type##_imm_op()

/* register shift: C helper (amount & 0xFF done there) */
#define thumb_shift_operation_reg(op_type)                                    \
  sh4_mov_imm(reg_a2, sh4_shift_kind_##op_type | sh4_shift_c_flags);         \
  generate_c_function_call(sh4_shift_reg);                                    \
  update_logical_flags_reg(a0)                                                \

#define thumb_shift(decode_type, op_type, value_type)                         \
{                                                                             \
  thumb_decode_##decode_type();                                               \
  generate_shift_load_operands_##value_type();                                \
  thumb_shift_operation_##value_type(op_type);                                \
  generate_store_reg(rv, rd);                                                 \
}                                                                             \

#define thumb_load_pc_pool_const(reg_rd, value)                               \
  generate_store_reg_i32(value, reg_rd)                                       \

#define thumb_access_memory_load(mem_type, reg_rd)                            \
  cycle_count += 2;                                                           \
  generate_fast_load(mem_type, pc);                                           \
  generate_store_reg(rv, reg_rd)                                              \

#define thumb_access_memory_store(mem_type, reg_rd)                           \
  cycle_count++;                                                              \
  generate_load_reg(a1, reg_rd);                                              \
  generate_fast_store(mem_type, generate_store_reg_i32(pc + 2, REG_PC))       \

#define thumb_access_memory_generate_address_pc_relative(offset, _rb, _ro)    \
  generate_load_pc(a0, (offset))                                              \

#define thumb_access_memory_generate_address_reg_imm_sp(offset, _rb, _ro)     \
  generate_load_reg(a0, _rb);                                                 \
  generate_add_imm(a0, (offset * 4))                                          \

#define thumb_access_memory_generate_address_reg_imm(offset, _rb, _ro)        \
  generate_load_reg(a0, _rb);                                                 \
  generate_add_imm(a0, (offset))                                              \

#define thumb_access_memory_generate_address_reg_reg(offset, _rb, _ro)        \
  generate_load_reg(a0, _rb);                                                 \
  generate_load_reg(a1, _ro);                                                 \
  generate_add(a0, a1)                                                        \

#define thumb_access_memory(access_type, op_type, _rd, _rb, _ro,              \
 address_type, offset, mem_type)                                              \
{                                                                             \
  thumb_decode_##op_type();                                                   \
  thumb_access_memory_generate_address_##address_type(offset, _rb, _ro);      \
  thumb_access_memory_##access_type(mem_type, _rd);                           \
}                                                                             \

#define thumb_block_address_preadjust_up()                                    \
  generate_add_imm(a0, (bit_count[reg_list] * 4))                             \

#define thumb_block_address_preadjust_down()                                  \
  generate_sub_imm(a0, (bit_count[reg_list] * 4))                             \

#define thumb_block_address_preadjust_push_lr()                               \
  generate_sub_imm(a0, ((bit_count[reg_list] + 1) * 4))                       \

#define thumb_block_address_preadjust_no()                                    \

#define thumb_block_address_postadjust_no(base_reg)                           \
  generate_store_reg(a0, base_reg)                                            \

#define thumb_block_address_postadjust_up(base_reg)                           \
  generate_add_imm(a0, (bit_count[reg_list] * 4));                            \
  generate_store_reg(a0, base_reg)                                            \

#define thumb_block_address_postadjust_down(base_reg)                         \
  generate_sub_imm(a0, (bit_count[reg_list] * 4));                            \
  generate_store_reg(a0, base_reg)                                            \

#define thumb_block_address_postadjust_pop_pc(base_reg)                       \
  generate_add_imm(a0, ((bit_count[reg_list] + 1) * 4));                      \
  generate_store_reg(a0, base_reg)                                            \

#define thumb_block_address_postadjust_push_lr(base_reg)                      \
  generate_store_reg(a0, base_reg)                                            \

#define thumb_block_memory_extra_no()                                         \

#define thumb_block_memory_extra_up()                                         \

#define thumb_block_memory_extra_down()                                       \

#define thumb_block_memory_extra_pop_pc()                                     \
  generate_load_reg(a0, REG_SAVE3);                                           \
  generate_add_imm(a0, (bit_count[reg_list] * 4));                            \
  generate_load_pc(a1, pc);                                                   \
  generate_load_call(execute_load_u32);                                       \
  generate_store_reg(rv, REG_PC);                                             \

/* after the fast / per-word paths join: a0 = the new PC for pop_pc */
#define thumb_block_memory_tail_pop_pc()                                      \
  generate_indirect_branch_cycle_update(thumb)                                \

#define thumb_block_memory_tail_no()
#define thumb_block_memory_tail_up()
#define thumb_block_memory_tail_down()
#define thumb_block_memory_tail_push_lr()

#define thumb_block_extra_words_no        0
#define thumb_block_extra_words_up        0
#define thumb_block_extra_words_down      0
#define thumb_block_extra_words_pop_pc    1
#define thumb_block_extra_words_push_lr   1
/* the final word of these is a checked (u32) store */
#define thumb_block_checked_store_no      1
#define thumb_block_checked_store_up      1
#define thumb_block_checked_store_down    1
#define thumb_block_checked_store_pop_pc  0
#define thumb_block_checked_store_push_lr 0

#define thumb_block_fast_load(post_op)                                        \
{                                                                             \
  u32 _n = bit_count[reg_list] + thumb_block_extra_words_##post_op;           \
  u32 _off = 0, _j;                                                           \
  if (_n)                                                                     \
  {                                                                           \
    sh4_block_fast_check(_n, sh4_block_table_read);                           \
    for (_j = 0; _j < 8; _j++)                                                \
      if ((reg_list >> _j) & 1)                                               \
      {                                                                       \
        sh4_movl_ld_disp(reg_rv, reg_s1, _off);                               \
        generate_store_reg(rv, _j);                                           \
        _off += 4;                                                            \
      }                                                                       \
    if (thumb_block_extra_words_##post_op)                                    \
    {                                                                         \
      sh4_movl_ld_disp(reg_rv, reg_s1, _off);                                 \
      generate_store_reg(rv, REG_PC);                                         \
    }                                                                         \
    sh4_block_fast_end_fast();                                                \
  }                                                                           \
}                                                                             \

#define thumb_block_fast_store(post_op)                                       \
{                                                                             \
  u32 _n = bit_count[reg_list] + thumb_block_extra_words_##post_op;           \
  u32 _off = 0, _j;                                                           \
  if (_n)                                                                     \
  {                                                                           \
    sh4_block_fast_check(_n, sh4_block_table_write);                          \
    if (thumb_block_checked_store_##post_op)                                  \
    {                                                                         \
      sh4_block_fast_tag_check(_n);                                           \
    }                                                                         \
    for (_j = 0; _j < 8; _j++)                                                \
      if ((reg_list >> _j) & 1)                                               \
      {                                                                       \
        generate_load_reg(a1, _j);                                            \
        sh4_movl_st_disp(reg_s1, reg_a1, _off);                               \
        _off += 4;                                                            \
      }                                                                       \
    if (thumb_block_extra_words_##post_op)                                    \
    {                                                                         \
      generate_load_reg(a1, REG_LR);                                          \
      sh4_movl_st_disp(reg_s1, reg_a1, _off);                                 \
    }                                                                         \
    sh4_block_fast_end_fast();                                                \
  }                                                                           \
}                                                                             \

#define thumb_block_memory_extra_push_lr(base_reg)                            \
  generate_load_reg(a0, REG_SAVE3);                                           \
  generate_add_imm(a0, (bit_count[reg_list] * 4));                            \
  generate_load_reg(a1, REG_LR);                                              \
  generate_fast_store(aligned_u32, )                                          \

#define thumb_block_memory_load()                                             \
  generate_fast_load(u32, pc);                                                \
  generate_store_reg(rv, i)                                                   \

#define thumb_block_memory_store()                                            \
  generate_load_reg(a1, i);                                                   \
  generate_fast_store(aligned_u32, )                                          \

#define thumb_block_memory_final_load()                                       \
  thumb_block_memory_load()                                                   \

#define thumb_block_memory_final_store()                                      \
  generate_load_reg(a1, i);                                                   \
  generate_fast_store(u32, generate_store_reg_i32(pc + 2, REG_PC))            \

#define thumb_block_memory_final_no(access_type)                              \
  thumb_block_memory_final_##access_type()                                    \

#define thumb_block_memory_final_up(access_type)                              \
  thumb_block_memory_final_##access_type()                                    \

#define thumb_block_memory_final_down(access_type)                            \
  thumb_block_memory_final_##access_type()                                    \

#define thumb_block_memory_final_push_lr(access_type)                         \
  thumb_block_memory_##access_type()                                          \

#define thumb_block_memory_final_pop_pc(access_type)                          \
  thumb_block_memory_##access_type()                                          \

#define thumb_block_memory(access_type, pre_op, post_op, base_reg)            \
{                                                                             \
  thumb_decode_rlist();                                                       \
  u32 i;                                                                      \
  u32 offset = 0;                                                             \
                                                                              \
  generate_load_reg(a0, base_reg);                                            \
  thumb_block_address_preadjust_##pre_op();                                   \
  generate_mov(t0, a0);                 /* writeback keeps the low bits */    \
  generate_and_imm(a0, ~0x03);                                                \
  generate_store_reg(a0, REG_SAVE3);                                          \
  generate_mov(a0, t0);                                                       \
  thumb_block_address_postadjust_##post_op(base_reg);                         \
                                                                              \
  sh4_block_fast_begin();                                                     \
  thumb_block_fast_##access_type(post_op);                                    \
  for(i = 0; i < 8; i++)                                                      \
  {                                                                           \
    if((reg_list >> i) & 0x01)                                                \
    {                                                                         \
      cycle_count++;                                                          \
      generate_load_reg(a0, REG_SAVE3);                                       \
      generate_add_imm(a0, offset)                                            \
      if(reg_list & ~((2 << i) - 1))                                          \
      {                                                                       \
        thumb_block_memory_##access_type();                                   \
        offset += 4;                                                          \
      }                                                                       \
      else                                                                    \
      {                                                                       \
        thumb_block_memory_final_##post_op(access_type);                      \
      }                                                                       \
    }                                                                         \
  }                                                                           \
                                                                              \
  thumb_block_memory_extra_##post_op();                                       \
  sh4_block_fast_join();                                                      \
  thumb_block_memory_tail_##post_op();                                        \
}                                                                             \

#define thumb_conditional_branch(condition)                                   \
{                                                                             \
  generate_cycle_update();                                                    \
  generate_condition_##condition(a0);                                         \
  sh4_idle_hint = sh4_thumb_idle_loop(                                        \
   block_exits[block_exit_position].branch_target, pc);                       \
  generate_branch_no_cycle_update(                                            \
   block_exits[block_exit_position].branch_source,                            \
   block_exits[block_exit_position].branch_target);                           \
  sh4_idle_hint = 0;                                                          \
  generate_branch_patch_conditional(backpatch_address, translation_ptr);      \
  block_exit_position++;                                                      \
}                                                                             \

/* ------------------------------------------------------------------ */
/* Branches, SWI                                                       */

static void function_cc execute_swi(u32 pc)
{
  // Open bus value after SWI
  reg[REG_BUS_VALUE] = 0xe3a02004;
  REG_MODE(MODE_SUPERVISOR)[6] = pc;
  REG_SPSR(MODE_SUPERVISOR) = reg[REG_CPSR];
  // Move to ARM mode, supervisor mode, disable IRQs
  reg[REG_CPSR] = (reg[REG_CPSR] & ~0x3F) | 0x13 | 0x80;
  set_cpu_mode(MODE_SUPERVISOR);
}

#define arm_conditional_block_header()                                        \
  generate_cycle_update();                                                    \
  generate_condition(a0);                                                     \

#define arm_b()                                                               \
  generate_branch()                                                           \

#define arm_bl()                                                              \
  generate_load_pc(a0, (pc + 4));                                             \
  generate_store_reg(a0, REG_LR);                                             \
  generate_branch()                                                           \

#define arm_bx()                                                              \
  arm_decode_branchx(opcode);                                                 \
  generate_load_reg_pc(a0, rn, 8);                                            \
  generate_indirect_branch_dual();                                            \

#define arm_swi()                                                             \
  collapse_flags(a0, a1);                                                     \
  generate_load_pc(arg0, (pc + 4));                                           \
  generate_c_function_call(execute_swi);                                      \
  generate_branch()                                                           \

#define thumb_b()                                                             \
  sh4_idle_hint = sh4_thumb_idle_loop(                                        \
   block_exits[block_exit_position].branch_target, pc);                       \
  generate_branch_cycle_update(                                               \
   block_exits[block_exit_position].branch_source,                            \
   block_exits[block_exit_position].branch_target);                           \
  sh4_idle_hint = 0;                                                          \
  block_exit_position++                                                       \

#define thumb_bl()                                                            \
  generate_load_pc(a0, ((pc + 2) | 0x01));                                    \
  generate_store_reg(a0, REG_LR);                                             \
  generate_branch_cycle_update(                                               \
   block_exits[block_exit_position].branch_source,                            \
   block_exits[block_exit_position].branch_target);                           \
  block_exit_position++                                                       \

#define thumb_blh()                                                           \
{                                                                             \
  thumb_decode_branch();                                                      \
  generate_load_pc(a0, ((pc + 2) | 0x01));                                    \
  generate_load_reg(a1, REG_LR);                                              \
  generate_store_reg(a0, REG_LR);                                             \
  generate_mov(a0, a1);                                                       \
  generate_add_imm(a0, (offset * 2));                                         \
  generate_indirect_branch_cycle_update(thumb);                               \
}                                                                             \

#define thumb_bx()                                                            \
{                                                                             \
  thumb_decode_hireg_op();                                                    \
  generate_load_reg_pc(a0, rs, 4);                                            \
  generate_indirect_branch_cycle_update(dual);                                \
}                                                                             \

#define thumb_process_cheats()                                                \
  generate_c_function_call(process_cheats);

#define arm_process_cheats()                                                  \
  generate_c_function_call(process_cheats);

#define thumb_swi()                                                           \
  collapse_flags(a0, a1);                                                     \
  generate_load_pc(arg0, (pc + 2));                                           \
  generate_c_function_call(execute_swi);                                      \
  generate_branch_cycle_update(                                               \
   block_exits[block_exit_position].branch_source,                            \
   block_exits[block_exit_position].branch_target);                           \
  block_exit_position++                                                       \

/* BIOS Div / DivArm, done in C (the SH4 has no divide instruction).
   Cycle costs match the ARM32 dynarec. */
void function_cc sh4_hle_div(void)
{
  s32 num = (s32)reg[0], den = (s32)reg[1];
  if (den == 0)
    return;
  if (den == -1)
  {
    reg[0] = (u32)(-(s64)num);
    reg[1] = 0;
  }
  else
  {
    reg[0] = (u32)(num / den);
    reg[1] = (u32)(num % den);
  }
  reg[3] = ((s32)reg[0] < 0) ? -(s32)reg[0] : reg[0];
}

void function_cc sh4_hle_div_arm(void)
{
  u32 t = reg[0];
  reg[0] = reg[1];
  reg[1] = t;
  if ((s32)reg[1] == 0)
  {
    reg[1] = reg[0];
    reg[0] = t;
    return;
  }
  sh4_hle_div();
}

#define arm_hle_div(cpu_mode)                                                 \
  cycle_count += 11 + 32;                                                     \
  generate_c_function_call(sh4_hle_div)                                       \

#define arm_hle_div_arm(cpu_mode)                                             \
  cycle_count += 14 + 32;                                                     \
  generate_c_function_call(sh4_hle_div_arm)                                   \

#define generate_translation_gate(type)                                       \
  generate_load_pc(a0, pc);                                                   \
  generate_indirect_branch_no_cycle_update(type)                              \

/* Register-specified shift (ARM data processing / Thumb ALU).
   kind: 0 lsl 1 lsr 2 asr 3 ror, +4 to update C. */
#ifdef SH4_COUNT
unsigned sh4_counts[16];
#define SH4_CNT(i) sh4_counts[i]++;
#else
#define SH4_CNT(i)
#endif

u32 function_cc sh4_shift_reg(u32 value, u32 amount, u32 kind)
{ SH4_CNT(0)
  u32 c = reg[REG_C_FLAG];
  amount &= 0xFF;
  if (amount == 0)
    return value;
  switch (kind & 3)
  {
    case 0:
      if (amount < 32) { c = (value >> (32 - amount)) & 1; value <<= amount; }
      else { c = (amount == 32) ? (value & 1) : 0; value = 0; }
      break;
    case 1:
      if (amount < 32) { c = (value >> (amount - 1)) & 1; value >>= amount; }
      else { c = (amount == 32) ? (value >> 31) : 0; value = 0; }
      break;
    case 2:
      if (amount < 32) { c = (value >> (amount - 1)) & 1; value = (u32)((s32)value >> amount); }
      else { value = (u32)((s32)value >> 31); c = value & 1; }
      break;
    default:
      amount &= 31;
      if (amount) { value = (value >> amount) | (value << (32 - amount)); }
      c = value >> 31;
      break;
  }
  if (kind & 4)
    reg[REG_C_FLAG] = c;
  return value;
}


/* ------------------------------------------------------------------ */
/* Memory handlers (C). Loads: (address, pc) -> value. Stores return a */
/* cpu alert (the asm wrappers act on it).                             */

#define sh4_rom_page(a)  memory_map_read[(a) >> 15]

u32 function_cc sh4_load_u32(u32 a, u32 pc)
{ SH4_CNT(1)
  if (!(a & 3))
  {
    switch (a >> 24)
    {
      case 0x02: return *(u32 *)(ewram + (a & 0x3FFFC));
      case 0x03: return *(u32 *)(iwram + 0x8000 + (a & 0x7FFC));
      case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C:
      {
        u8 *p = sh4_rom_page(a);
        if (p)
          return *(u32 *)(p + (a & 0x7FFC));
        break;
      }
    }
  }
  reg[REG_PC] = pc;
  return read_memory32(a);
}

u32 function_cc sh4_load_u16(u32 a, u32 pc)
{ SH4_CNT(2)
  if (!(a & 1))
  {
    switch (a >> 24)
    {
      case 0x02: return *(u16 *)(ewram + (a & 0x3FFFE));
      case 0x03: return *(u16 *)(iwram + 0x8000 + (a & 0x7FFE));
      case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C:
      {
        u8 *p = sh4_rom_page(a);
        if (p)
          return *(u16 *)(p + (a & 0x7FFE));
        break;
      }
    }
  }
  reg[REG_PC] = pc;
  return read_memory16(a);
}

u32 function_cc sh4_load_s16(u32 a, u32 pc)
{ SH4_CNT(3)
  if (!(a & 1))
  {
    switch (a >> 24)
    {
      case 0x02: return (u32)(s32)*(s16 *)(ewram + (a & 0x3FFFE));
      case 0x03: return (u32)(s32)*(s16 *)(iwram + 0x8000 + (a & 0x7FFE));
      case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C:
      {
        u8 *p = sh4_rom_page(a);
        if (p)
          return (u32)(s32)*(s16 *)(p + (a & 0x7FFE));
        break;
      }
    }
  }
  reg[REG_PC] = pc;
  return read_memory16s(a);
}

u32 function_cc sh4_load_u8(u32 a, u32 pc)
{ SH4_CNT(4)
  switch (a >> 24)
  {
    case 0x02: return ewram[a & 0x3FFFF];
    case 0x03: return iwram[0x8000 + (a & 0x7FFF)];
    case 0x08: case 0x09: case 0x0A: case 0x0B: case 0x0C:
    {
      u8 *p = sh4_rom_page(a);
      if (p)
        return p[a & 0x7FFF];
      break;
    }
  }
  reg[REG_PC] = pc;
  return read_memory8(a);
}

u32 function_cc sh4_load_s8(u32 a, u32 pc)
{ SH4_CNT(5)
  return (u32)(s32)(s8)sh4_load_u8(a, pc);
}

u32 function_cc sh4_store_u32_c(u32 a, u32 v)
{ SH4_CNT(6)
  a &= ~3;
  switch (a >> 24)
  {
    case 0x02:
      *(u32 *)(ewram + (a & 0x3FFFF)) = v;
      return *(u32 *)(ewram + (a & 0x3FFFF) + 0x40000) ? CPU_ALERT_SMC : 0;
    case 0x03:
      *(u32 *)(iwram + 0x8000 + (a & 0x7FFF)) = v;
      return *(u32 *)(iwram + (a & 0x7FFF)) ? CPU_ALERT_SMC : 0;
    default:
      return write_memory32(a, v);
  }
}

u32 function_cc sh4_store_aligned_u32_c(u32 a, u32 v)
{ SH4_CNT(7)
  a &= ~3;
  switch (a >> 24)
  {
    case 0x02: *(u32 *)(ewram + (a & 0x3FFFF)) = v; return 0;
    case 0x03: *(u32 *)(iwram + 0x8000 + (a & 0x7FFF)) = v; return 0;
    default:   return write_memory32(a, v);
  }
}

u32 function_cc sh4_store_u16_c(u32 a, u32 v)
{ SH4_CNT(8)
  a &= ~1;
  switch (a >> 24)
  {
    case 0x02:
      *(u16 *)(ewram + (a & 0x3FFFF)) = v;
      return *(u16 *)(ewram + (a & 0x3FFFF) + 0x40000) ? CPU_ALERT_SMC : 0;
    case 0x03:
      *(u16 *)(iwram + 0x8000 + (a & 0x7FFF)) = v;
      return *(u16 *)(iwram + (a & 0x7FFF)) ? CPU_ALERT_SMC : 0;
    default:
      return write_memory16(a, v);
  }
}

u32 function_cc sh4_store_u8_c(u32 a, u32 v)
{ SH4_CNT(9)
  switch (a >> 24)
  {
    case 0x02:
      ewram[a & 0x3FFFF] = v;
      return ewram[(a & 0x3FFFF) + 0x40000] ? CPU_ALERT_SMC : 0;
    case 0x03:
      iwram[0x8000 + (a & 0x7FFF)] = v;
      return iwram[a & 0x7FFF] ? CPU_ALERT_SMC : 0;
    default:
      return write_memory8(a, v);
  }
}

static inline void sh4_collapse_flags(void)
{
  reg[REG_CPSR] = (reg[REG_N_FLAG] << 31) | (reg[REG_Z_FLAG] << 30) |
                  (reg[REG_C_FLAG] << 29) | (reg[REG_V_FLAG] << 28) |
                  (reg[REG_CPSR] & 0xFF);
}

/* after a store with side effects: returns non-zero if the CPU halted */
u32 function_cc sh4_store_epilogue_c(u32 alert)
{
  sh4_collapse_flags();
  if (alert & CPU_ALERT_SMC)
    flush_translation_cache_ram();
  if (alert & CPU_ALERT_IRQ)
    check_and_raise_interrupts();
  return alert & CPU_ALERT_HALT;
}

u32 function_cc sh4_update_gba_c(u32 pc, s32 cycles)
{ SH4_CNT(10)
  reg[REG_PC] = pc;
  sh4_collapse_flags();
  return update_gba(cycles);
}

u32 function_cc sh4_vram_c(u32 pc, u32 thumb, s32 cycles)
{
  u32 ret;
  reg[REG_PC] = pc;
  sh4_collapse_flags();
  if (thumb)
    reg[REG_CPSR] |= 0x20;
  else
    reg[REG_CPSR] &= ~0x20;
  ret = execute_arm_vram(cycles);
  extract_flags();
  return ret;
}

void *sh4_fn_table[SH4FN_COUNT] =
{
  (void *)sh4_load_u8,
  (void *)sh4_write_fast,
  (void *)sh4_load_u16,
  (void *)sh4_tag_fast,
  (void *)sh4_load_u32,
  (void *)execute_store_u8,
  (void *)execute_store_u16,
  (void *)execute_store_u32,
  (void *)execute_store_aligned_u32,
  (void *)sh4_update_gba,
  (void *)sh4_indirect_branch_arm,
  (void *)sh4_indirect_branch_thumb,
  (void *)sh4_indirect_branch_dual,
  (void *)execute_store_cpsr,
  (void *)execute_spsr_restore,
  (void *)sh4_shift_reg,
  (void *)execute_swi,
  (void *)process_cheats,
  (void *)execute_arm_block_user,
  (void *)sh4_hle_div,
  (void *)sh4_hle_div_arm,
  (void *)execute_vram_arm,
  (void *)execute_vram_thumb,
  (void *)sh4_load_s8,
  (void *)sh4_load_s16,
};

/* ------------------------------------------------------------------ */
/* Runtime glue                                                        */

u32 sh4_execute_arm_translate_internal(u32 cycles, void *regptr);

void init_emitter(bool must_swap)
{
  (void)must_swap;
  rom_cache_watermark = INITIAL_ROM_WATERMARK;
  init_bios_hooks();
}

u32 execute_arm_translate(u32 cycles)
{
  extract_flags();
  return sh4_execute_arm_translate_internal(cycles, &reg[0]);
}

#endif
