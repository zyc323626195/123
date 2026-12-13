/* ==========================================================================
 *  faults.c  --  exception entry, fault decoding and a recoverable probe
 *
 *  Two things live here:
 *
 *   1. The default handlers for every architectural exception.  They print the
 *      stacked frame and the fault status registers, then halt.  Hand written,
 *      no CMSIS :)
 *
 *   2. A "fault probe": a helper that performs a single memory access which is
 *      *expected* to fault and then recovers from it by advancing the stacked
 *      PC past the faulting instruction.  Check no. 3 uses it to find out
 *      whether the debug/trace register block at 0xE0001000 is really there,
 *      which a real Cortex-M3 answers and QEMU does not decode at all.
 * ========================================================================== */
#include "faults.h"
#include "console.h"
#include "mps2_an385.h"

/* Exception frame pushed by the hardware on exception entry (no FPU on the
 * Cortex-M3, so this is the basic frame without the S0..S15 extension).     */
typedef struct {
    uint32_t r0;
    uint32_t r1;
    uint32_t r2;
    uint32_t r3;
    uint32_t r12;
    uint32_t lr;
    uint32_t pc;
    uint32_t xpsr;
} exc_frame_t;

/* -------------------------------------------------------------------------
 * fault probe state
 * ------------------------------------------------------------------------- */
static volatile int      s_probe_armed;
static volatile uint32_t s_probe_value;
static volatile uint32_t s_probe_cfsr;
static volatile uint32_t s_probe_hfsr;
static volatile uint32_t s_probe_bfar;

/* Decode whether the Thumb instruction at `pc` is 16 or 32 bit wide. The
 * top three bits of the first halfword tell us: 0b11101/0b11110/0b11111
 * introduce a 32 bit Thumb-2 encoding.                                     */
static uint32_t insn_size(uint32_t pc)
{
    uint16_t hw = *(const uint16_t *)(uintptr_t)pc;

    if ((hw >> 11) == 0x1Du || (hw >> 11) == 0x1Eu || (hw >> 11) == 0x1Fu)
        return 4u;
    return 2u;
}

/* -------------------------------------------------------------------------
 * stacked frame helpers
 * ------------------------------------------------------------------------- */
static void print_fault_banner(const char *name)
{
    printf("\n");
    printf("!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!\n");
    printf("!! FATAL EXCEPTION: %s\n", name);
    printf("!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!\n");
}

static void print_frame(const exc_frame_t *f)
{
    printf("   stacked frame : R0=%08x R1=%08x R2=%08x R3=%08x\n",
           f->r0, f->r1, f->r2, f->r3);
    printf("                   R12=%08x LR=%08x PC=%08x xPSR=%08x\n",
           f->r12, f->lr, f->pc, f->xpsr);
}

static void print_status_registers(void)
{
    uint32_t cfsr = REG32(SCB_CFSR);
    uint32_t hfsr = REG32(SCB_HFSR);

    printf("   CFSR          : %08x  (MMFSR=%02x BFSR=%02x UFSR=%04x)\n",
           cfsr, cfsr & 0xFFu, (cfsr >> 8) & 0xFFu, (cfsr >> 16) & 0xFFFFu);
    printf("   HFSR          : %08x   DFSR=%08x\n", hfsr, REG32(SCB_DFSR));

    if (cfsr & 0x00000082u)      /* MMARVALID / IACCVIOL */
        printf("   MMFAR         : %08x\n", REG32(SCB_MMFAR));
    if (cfsr & 0x00008200u)      /* BFARVALID / IBUSERR => address valid */
        printf("   BFAR          : %08x\n", REG32(SCB_BFAR));

    if (cfsr & (1u << 0))
        printf("   -> IACCVIOL  : instruction access violation\n");
    if (cfsr & (1u << 1))
        printf("   -> DACCVIOL  : data access violation\n");
    if (cfsr & (1u << 7))
        printf("   -> MMARVALID : MMFAR holds the faulting address\n");
    if (cfsr & (1u << 8))
        printf("   -> IBUSERR   : instruction prefetch produced a bus error\n");
    if (cfsr & (1u << 9))
        printf("   -> PRECISERR : precise data bus error\n");
    if (cfsr & (1u << 10))
        printf("   -> IMPRECISERR: imprecise data bus error\n");
    if (cfsr & (1u << 15))
        printf("   -> BFARVALID : BFAR holds the faulting address\n");
    if (cfsr & (1u << 16))
        printf("   -> UNDEFINSTR: undefined instruction\n");
    if (cfsr & (1u << 17))
        printf("   -> INVSTATE  : invalid EPSR.T / ARM state\n");
    if (cfsr & (1u << 18))
        printf("   -> INVPC     : invalid EXC_RETURN\n");
    if (cfsr & (1u << 19))
        printf("   -> NOCP      : coprocessor access (no FPU on M3!)\n");
    if (cfsr & (1u << 24))
        printf("   -> UNALIGNED : unaligned access trapped\n");
    if (cfsr & (1u << 25))
        printf("   -> DIVBYZERO : SDIV/UDIV by zero\n");
}

void fatal_halt(void)
{
    printf("\n[FATAL] halted: the core is parked in an infinite loop, "
           "reset the machine to restart.\n");
    for (;;)
        __asm volatile("wfi");
}

/* Park the core without shouting: used at the end of a successful run. */
void halt_forever(void)
{
    for (;;)
        __asm volatile("wfi");
}

/* -------------------------------------------------------------------------
 * The C side of the hard fault handler.  It is entered with
 *     r0 = pointer to the stacked exception frame
 *     r1 = EXC_RETURN value
 * and it *returns through the exception return mechanism*: the assembler stub
 * below tail branches here with LR still holding EXC_RETURN, so the normal
 * function epilogue (bx lr) performs the exception return.  This is what makes
 * the recoverable probe possible at all.
 * ------------------------------------------------------------------------- */
void hardfault_c(uint32_t *frame_words, uint32_t exc_return)
{
    exc_frame_t *f = (exc_frame_t *)frame_words;
    uint32_t cfsr = REG32(SCB_CFSR);

    if (s_probe_armed) {
        /* Recoverable probe: remember what happened, skip the instruction
         * that faulted, clear the sticky status bits and go back.          */
        s_probe_cfsr = cfsr;
        s_probe_hfsr = REG32(SCB_HFSR);
        s_probe_bfar = REG32(SCB_BFAR);
        s_probe_value = 0xFFFFFFFFu;      /* sentinel: "read did not happen" */

        REG32(SCB_CFSR) = cfsr;           /* write 1 to clear */
        REG32(SCB_HFSR) = REG32(SCB_HFSR);

        f->pc += insn_size(f->pc);
        s_probe_armed = 0;
        return;                            /* -> exception return */
    }

    print_fault_banner("HARD FAULT");
    print_frame(f);
    print_status_registers();
    printf("   EXC_RETURN    : %08x\n", exc_return);
    fatal_halt();
}

/* -------------------------------------------------------------------------
 * Recoverable single access probe.
 *
 * Returns 1 when the access completed (value stored in *out), or 0 when the
 * access faulted (the handler already advanced the stacked PC so execution
 * simply continues after the load).
 * ------------------------------------------------------------------------- */
int fault_probe_read(uint32_t address, uint32_t *out)
{
    /* A #pragma keeps the load from being folded into the surrounding code;
     * the barrier forces the compiler to emit the load here.               */
    s_probe_armed = 1;
    s_probe_value = 0;

    __asm volatile("" ::: "memory");
    REG32(address);                       /* the access under test */
    __asm volatile("" ::: "memory");

    if (s_probe_armed == 0) {
        /* faulted */
        s_probe_armed = 0;
        if (out)
            *out = s_probe_value;
        return 0;
    }

    s_probe_armed = 0;
    if (out)
        *out = REG32(address);            /* read again, no fault this time */
    return 1;
}

uint32_t fault_probe_last_cfsr(void) { return s_probe_cfsr; }
uint32_t fault_probe_last_hfsr(void) { return s_probe_hfsr; }
uint32_t fault_probe_last_bfar(void) { return s_probe_bfar; }

/* -------------------------------------------------------------------------
 * Assembler stubs.  One stub is shared by all the fault exceptions so that
 * an escalation to HardFault, or a handler enabled through SHCSR, behaves the
 * same way.                                                                */
void __attribute__((naked)) HardFault_Handler(void)
{
    __asm volatile(
        "tst    lr, #4          \n"   /* which stack holds the frame?      */
        "ite    eq              \n"
        "mrseq  r0, msp         \n"
        "mrsne  r0, psp         \n"
        "mov    r1, lr          \n"
        "b      hardfault_c     \n");
}

void __attribute__((naked)) MemManage_Handler(void)
{
    __asm volatile(
        "tst    lr, #4          \n"
        "ite    eq              \n"
        "mrseq  r0, msp         \n"
        "mrsne  r0, psp         \n"
        "mov    r1, lr          \n"
        "b      hardfault_c     \n");
}

void __attribute__((naked)) BusFault_Handler(void)
{
    __asm volatile(
        "tst    lr, #4          \n"
        "ite    eq              \n"
        "mrseq  r0, msp         \n"
        "mrsne  r0, psp         \n"
        "mov    r1, lr          \n"
        "b      hardfault_c     \n");
}

void __attribute__((naked)) UsageFault_Handler(void)
{
    __asm volatile(
        "tst    lr, #4          \n"
        "ite    eq              \n"
        "mrseq  r0, msp         \n"
        "mrsne  r0, psp         \n"
        "mov    r1, lr          \n"
        "b      hardfault_c     \n");
}

void NMI_Handler(void)
{
    print_fault_banner("NMI");
    fatal_halt();
}

void SVC_Handler(void)
{
    printf("\n[SVC] supervisor call executed (no RTOS here)\n");
}

void DebugMon_Handler(void)
{
    printf("\n[DEBUGMON] debug monitor exception\n");
}

void PendSV_Handler(void)
{
    printf("\n[PENDSV] pendable service call\n");
}

void SysTick_Handler(void)
{
    /* Deliberately empty: the timing checks poll SYST_CVR instead of taking
     * an interrupt, so that the measurement does not perturb itself.       */
}

void Default_Handler(void)
{
    print_fault_banner("UNEXPECTED IRQ (Default_Handler)");
    fatal_halt();
}
