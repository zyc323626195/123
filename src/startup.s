/* ==========================================================================
 *  startup.s  --  hand written Cortex-M3 boot code for MPS2 AN385
 *
 *  This file contains:
 *      * the 16 entry architectural exception vector table + 32 external IRQs
 *      * the reset handler (copy .data, zero .bss, call SystemInit / main)
 *      * the load address base for VTOR (@ 0x00000000, code SSRAM)
 *
 *  Constraints imposed by the exercise:
 *      * no CMSIS, no vendor SDK, no HAL, no IDE, no RTOS
 *      * no semihosting  ->  no BKPT 0xAB anywhere in this project
 *
 *  Target: ARM Cortex-M3, ARMv7-M, Thumb-2 only, 4 GiB code SSRAM @ 0x0,
 *          4 GiB ... (see linker script for the real, much smaller ranges)
 * ========================================================================== */

    .syntax unified
    .cpu cortex-m3
    .thumb

/* --------------------------------------------------------------------------
 * Exception vector table.
 *
 * The Cortex-M3 always fetches vector[0] into MSP and vector[1] into PC on
 * reset, so the table must sit at the base of the code region (0x00000000)
 * and its first word must be the *initial* stack pointer (the stack grows
 * downwards, hence the top of RAM).
 * -------------------------------------------------------------------------- */
    .section .isr_vector, "a", %progbits
    .align  2
    .global g_vectors
    .type   g_vectors, %object

g_vectors:
    .word   _estack                 /* 0x00 : initial MSP (top of RAM)        */
    .word   Reset_Handler           /* 0x04 : reset                           */
    .word   NMI_Handler             /* 0x08 : non maskable interrupt          */
    .word   HardFault_Handler       /* 0x0C : hard fault                      */
    .word   MemManage_Handler       /* 0x10 : MPU fault                       */
    .word   BusFault_Handler        /* 0x14 : bus error                       */
    .word   UsageFault_Handler      /* 0x18 : undefined instr / unaligned     */
    .word   0                       /* 0x1C : reserved                        */
    .word   0                       /* 0x20 : reserved                        */
    .word   0                       /* 0x24 : reserved                        */
    .word   0                       /* 0x28 : reserved                        */
    .word   SVC_Handler             /* 0x2C : supervisor call                 */
    .word   DebugMon_Handler        /* 0x30 : debug monitor                   */
    .word   0                       /* 0x34 : reserved                        */
    .word   PendSV_Handler          /* 0x38 : pendable service call           */
    .word   SysTick_Handler         /* 0x3C : system tick timer               */

    /* External interrupts IRQ0 .. IRQ31 (CMSDK timers, UARTs, GPIO ...) */
    .rept   32
    .word   Default_Handler
    .endr

    .size   g_vectors, . - g_vectors

/* --------------------------------------------------------------------------
 * Reset handler.
 *
 * Hardware already loaded MSP from vector[0] before we get here, but the
 * value is re-asserted so the routine is also safe when it is entered
 * directly (debugger, or a loader that did not honour the vector table).
 * -------------------------------------------------------------------------- */
    .section .text.Reset_Handler, "ax", %progbits
    .align  2
    .global Reset_Handler
    .type   Reset_Handler, %function
    .thumb_func
Reset_Handler:
    /* 1. make sure the stack pointer is sane before touching anything else */
    ldr     r0, =_estack
    mov     sp, r0

    /* 2. copy the initialised data segment  .data  from code-SSRAM into RAM.
     *    _sidata = LMA in the code region, _sdata/_edata = VMA in RAM.      */
    ldr     r0, =_sidata
    ldr     r1, =_sdata
    ldr     r2, =_edata
copy_data:
    cmp     r1, r2
    bhs     copy_data_done
    ldr     r3, [r0], #4
    str     r3, [r1], #4
    b       copy_data

copy_data_done:
    /* 3. zero the .bss segment (C standard requires all static storage
     *    without an initialiser to read as zero).                         */
    ldr     r1, =_sbss
    ldr     r2, =_ebss
    movs    r3, #0
zero_bss:
    cmp     r1, r2
    bhs     zero_bss_done
    str     r3, [r1], #4
    b       zero_bss

zero_bss_done:
    /* 4. hand over to C.  SystemInit() is our own board bring-up, it is
     *    *not* a CMSIS function.                                           */
    bl      SystemInit
    bl      main

    /* 5. main() must not return.  If it does, park the core in an
     *    infinite loop instead of executing whatever follows.              */
    bl      fatal_halt
    b       .

    .size   Reset_Handler, . - Reset_Handler
    .ltorg

/* --------------------------------------------------------------------------
 * Weak default handlers live in faults.c; keeping them out of this file
 * means an application may override any single vector just by defining a
 * function with the same name.
 * -------------------------------------------------------------------------- */
