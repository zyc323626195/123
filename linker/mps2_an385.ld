/* ==========================================================================
 *  mps2_an385.ld  --  linker script for the ARM MPS2 AN385 board
 *
 *  Memory map (ARM MPS2 AN385, as modelled by QEMU -M mps2-an385):
 *
 *      0x00000000 .. 0x003FFFFF   ZBT SSRAM1  -- code region, 4 MiB, writable
 *      0x00400000 .. 0x007FFFFF   ZBT SSRAM1 mirror (aliased, unused here)
 *      0x20000000 .. 0x203FFFFF   ZBT SSRAM2/3 -- data region, 4 MiB
 *      0x40004000                 CMSDK APB UART0 (serial console)
 *      0x4002F000                 MPS2 serial configuration controller (SCC)
 *      0xE000E000                 private peripheral bus (NVIC, SysTick, SCB)
 *
 *  There is no flash and no bootloader: the whole image is executed in place
 *  from SSRAM at 0x0, which is why .text needs no relocation.
 * ========================================================================== */

ENTRY(Reset_Handler)

MEMORY
{
    CODE (rx)  : ORIGIN = 0x00000000, LENGTH = 4M    /* ZBT SSRAM1          */
    RAM  (rwx) : ORIGIN = 0x20000000, LENGTH = 4M    /* ZBT SSRAM2 + SSRAM3 */
}

/* Top of the data region acts as the initial stack pointer. The stack grows
 * downwards from here towards .bss, so this leaves room for both.          */
_estack = ORIGIN(RAM) + LENGTH(RAM);

/* Minimum guaranteed free RAM once the image is linked (AbortLinkerError)   */
_Min_Heap_Size  = 0x0000;      /* no malloc: freestanding firmware           */
_Min_Stack_Size = 0x2000;      /* 8 KiB stack, asserted below               */

SECTIONS
{
    /* ---- exception vector table: must be the very first thing at 0x0 --- */
    .isr_vector :
    {
        . = ALIGN(4);
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } > CODE

    /* ---- code, constants and unwind tables ---------------------------- */
    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.glue_7)
        *(.glue_7t)
        *(.eh_frame)
        KEEP(*(.init))
        KEEP(*(.fini))
        . = ALIGN(4);
        _etext = .;
    } > CODE

    .rodata :
    {
        . = ALIGN(4);
        *(.rodata)
        *(.rodata*)
        . = ALIGN(4);
    } > CODE

    /* ARM exception unwinding tables occupy no code space on M-profile, but
     * the linker still wants them placed explicitly to avoid orphaned
     * sections / a section overlap error.                                  */
    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > CODE
    .ARM :
    {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } > CODE

    /* ---- initialised data: lives in code SSRAM (LMA), runs from RAM --- */
    .data :
    {
        . = ALIGN(4);
        _sdata = .;                 /* VMA start (in RAM)                   */
        *(.data)
        *(.data*)
        . = ALIGN(4);
        _edata = .;                 /* VMA end                              */
    } > RAM AT> CODE

    _sidata = LOADADDR(.data);      /* LMA: where the bytes are stored      */

    /* ---- zero initialised data ---------------------------------------- */
    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        __bss_start__ = _sbss;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
        __bss_end__ = _ebss;
    } > RAM

    /* ---- link time stack budget check --------------------------------- */
    ._user_heap_stack (NOLOAD) :
    {
        . = ALIGN(8);
        PROVIDE(end = .);
        PROVIDE(_end = .);
        . = . + _Min_Heap_Size;
        . = . + _Min_Stack_Size;
        . = ALIGN(8);
    } > RAM

    /DISCARD/ :
    {
        libc.a(*)
        libm.a(*)
        libgcc.a(*)
    }

    .ARM.attributes 0 : { *(.ARM.attributes) }
}

ASSERT(_estack - _ebss >= _Min_Stack_Size,
       "error: less than 8 KiB of stack space left, reduce .bss")
ASSERT(_sidata % 4 == 0, "error: .data load address is not word aligned")
