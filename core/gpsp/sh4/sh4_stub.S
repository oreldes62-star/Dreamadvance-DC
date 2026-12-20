/* gameplaySP - SuperH SH-4 dynarec runtime stubs
 *
 * Copyright (C) 2006 Exophase <exophase@gmail.com>
 * SH-4 backend: DreamAdvance project, 2026.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation; either version 2 of
 * the License, or (at your option) any later version.
 *
 * Registers while translated code runs (see sh4_emit.h):
 *   r8 = &reg[0], r9 = cycles, r10 = block PC, r11 = &reg[16],
 *   r12 = &sh4_fn_table[0], r15 = stack (saved_sp while in JIT code)
 */

#include "../gpsp_config.h"

#define CAT2(a, b) a##b
#define CAT(a, b) CAT2(a, b)
#ifdef __USER_LABEL_PREFIX__
#define SYM(x) CAT(__USER_LABEL_PREFIX__, x)
#else
#define SYM(x) x
#endif

#define FUNC(x) .global SYM(x) ; .align 2 ; SYM(x):

/* reg[] word offsets from r11 (= &reg[16]) */
#define OFF_CPSR        ((16 - 16) * 4)
#define OFF_HALT        ((18 - 16) * 4)

  .text
  .align 2

/* u32 sh4_execute_arm_translate_internal(u32 cycles, void *regptr) */
FUNC(sh4_execute_arm_translate_internal)
  mov.l   r8, @-r15
  mov.l   r9, @-r15
  mov.l   r10, @-r15
  mov.l   r11, @-r15
  mov.l   r12, @-r15
  mov.l   r13, @-r15
  mov.l   r14, @-r15
  sts.l   pr, @-r15
  mov.l   .Lsaved_sp, r0
  mov.l   r15, @r0
  mov     r4, r9
  mov     r5, r8
  mov     r8, r11
  add     #64, r11
  mov.l   .Lfn_table, r12
  mov.l   .Lread_fast, r13
  mov.l   .Lram_limit, r14
  mov.l   @(OFF_HALT, r11), r0
  tst     r0, r0
  bt      lookup_pc
  bra     cpu_sleep_loop
  nop

/* Jump to the block of reg[PC] (ARM or Thumb from the CPSR) */
lookup_pc:
  mov.l   .Lsaved_sp, r0
  mov.l   @r0, r15
  mov.l   @(60, r8), r4
  mov.l   @(OFF_CPSR, r11), r0
  tst     #0x20, r0
  bt      1f
  mov.l   .Lblock_lookup_thumb, r1
  jsr     @r1
  nop
  jmp     @r0
  nop
1:
  mov.l   .Lblock_lookup_arm, r1
  jsr     @r1
  nop
  jmp     @r0
  nop

/* Leave the translated code: back to sh4_execute_arm_translate_internal's
   caller */
return_to_main:
  mov.l   .Lsaved_sp, r1
  mov.l   @r1, r15
  lds.l   @r15+, pr
  mov.l   @r15+, r14
  mov.l   @r15+, r13
  mov.l   @r15+, r12
  mov.l   @r15+, r11
  mov.l   @r15+, r10
  mov.l   @r15+, r9
  rts
  mov.l   @r15+, r8

/* The CPU is halted: run events until an interrupt wakes it up */
cpu_sleep_loop:
  mov     r9, r4
  mov.l   .Lupdate_gba, r1
  jsr     @r1
  nop
  cmp/pz  r0
  bf      return_to_main
  mov.l   .Lmask_cycles, r1
  mov     r0, r9
  and     r1, r9
  bra     lookup_pc
  nop

/* r4 = current PC. Called (jsr) from translated code when the cycle
   counter ran out. Returns to the caller unless a frame is complete
   (back to main) or the PC changed (interrupt). */
FUNC(sh4_update_gba)
  sts.l   pr, @-r15
  mov     r9, r5
  mov.l   .Lupdate_gba_c, r1
  jsr     @r1
  nop
  lds.l   @r15+, pr
  cmp/pz  r0
  bf      return_to_main
  mov.l   .Lmask_cycles, r1
  mov     r0, r9
  and     r1, r9
  mov.l   .Lbit30, r1
  tst     r1, r0
  bf      lookup_pc
  rts
  nop

/* r4 = target address. Jumped to (not called) from translated code */
FUNC(sh4_indirect_branch_arm)
  mov.l   .Lblock_lookup_arm, r1
  jsr     @r1
  nop
  jmp     @r0
  nop

FUNC(sh4_indirect_branch_thumb)
  mov.l   .Lblock_lookup_thumb, r1
  jsr     @r1
  nop
  jmp     @r0
  nop

FUNC(sh4_indirect_branch_dual)
  mov.l   .Lblock_lookup_dual, r1
  jsr     @r1
  nop
  jmp     @r0
  nop

/* r4 = PC inside VRAM: interpret until execution leaves it */
FUNC(execute_vram_arm)
  bra     vram_common
  mov     #0, r5

FUNC(execute_vram_thumb)
  mov     #1, r5
vram_common:
  mov     r9, r6
  mov.l   .Lvram_c, r1
  jsr     @r1
  nop
  cmp/pz  r0
  bf      return_to_main
  mov.l   .Lmask_cycles, r1
  mov     r0, r9
  and     r1, r9
  bra     lookup_pc
  nop

/* Stores: r4 = address, r5 = value. Called from translated code. The C
   part returns a cpu alert; any alert (SMC, IRQ, HALT) restarts at
   reg[PC], which the translated code stored before the call. */
#define STORE_STUB(name, cfunc)                                               \
FUNC(name)                                                                    \
  sts.l   pr, @-r15                                                         ; \
  mov.l   9f, r1                                                            ; \
  jsr     @r1                                                               ; \
  nop                                                                       ; \
  lds.l   @r15+, pr                                                         ; \
  tst     r0, r0                                                            ; \
  bf      8f                                                                ; \
  rts                                                                       ; \
  nop                                                                       ; \
8:                                                                          ; \
  bra     write_epilogue                                                    ; \
  nop                                                                       ; \
  .align 2                                                                  ; \
9:                                                                          ; \
  .long   SYM(cfunc)

STORE_STUB(execute_store_u8, sh4_store_u8_c)
STORE_STUB(execute_store_u16, sh4_store_u16_c)
STORE_STUB(execute_store_u32, sh4_store_u32_c)
STORE_STUB(execute_store_aligned_u32, sh4_store_aligned_u32_c)

write_epilogue:
  mov     r0, r4
  mov.l   .Lepilogue_c, r1
  jsr     @r1
  nop
  tst     r0, r0
  bt      1f
  bra     cpu_sleep_loop
  nop
1:
  bra     lookup_pc
  nop

  .align 2
.Lsaved_sp:           .long sh4_saved_sp
.Lfn_table:           .long SYM(sh4_fn_table)
.Lread_fast:          .long SYM(sh4_read_fast)
.Lram_limit:          .long 0x10000000
.Lblock_lookup_arm:   .long SYM(block_lookup_address_arm)
.Lblock_lookup_thumb: .long SYM(block_lookup_address_thumb)
.Lblock_lookup_dual:  .long SYM(block_lookup_address_dual)
.Lupdate_gba:         .long SYM(update_gba)
.Lupdate_gba_c:       .long SYM(sh4_update_gba_c)
.Lvram_c:             .long SYM(sh4_vram_c)
.Lepilogue_c:         .long SYM(sh4_store_epilogue_c)
.Lmask_cycles:        .long 0x7FFF
.Lbit30:              .long 0x40000000

  .data
  .align 2
sh4_saved_sp:
  .long 0

/* Translation caches (executable on Linux test builds) */
#if defined(__linux__)
  .section .jit,"awx",%nobits
#else
  .section .bss
#endif
  .align 5
  .global SYM(rom_translation_cache)
SYM(rom_translation_cache):
  .space ROM_TRANSLATION_CACHE_SIZE
  .global SYM(ram_translation_cache)
SYM(ram_translation_cache):
  .space RAM_TRANSLATION_CACHE_SIZE

#if defined(__linux__) && defined(__ELF__)
  .section .note.GNU-stack,"",%progbits
#endif
