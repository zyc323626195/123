/* ==========================================================================
 *  main.c  --  firmware entry point
 *
 *  Boots, prints the boot trace that proves the startup code did its job,
 *  runs the three environment checks, prints a verdict and parks the core.
 * ========================================================================== */
#include "console.h"
#include "detection.h"
#include "faults.h"
#include "mps2_an385.h"
#include "uart.h"

/* symbols provided by the linker script */
extern uint32_t _estack;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;
extern uint32_t _etext;
extern uint32_t g_vectors;

/* Registers the watchdog... there is none on this board image, but the timer
 * block is still worth showing in the trace. */

void SystemInit(void)
{
    uart_init();
}

static void banner(void)
{
    printf("\n");
    printf("==============================================================\n");
    printf(" MPS2-AN385 bare-metal firmware  |  ARM Cortex-M3 @ 25 MHz\n");
    printf(" hand written vectors + linker script, no SDK / HAL / RTOS\n");
    printf(" built " __DATE__ " " __TIME__ " with " __VERSION__ "\n");
    printf("==============================================================\n");
}

static void boot_trace(void)
{
    printf("\n[BOOT] reset vector table @ 0x%08x\n", (unsigned)(uintptr_t)&g_vectors);
    printf("[BOOT] initial MSP  = 0x%08x (top of RAM)\n", (unsigned)(uintptr_t)&_estack);
    printf("[BOOT] .data        = 0x%08x..0x%08x  (load image 0x%08x)\n",
           (unsigned)(uintptr_t)&_sdata, (unsigned)(uintptr_t)&_edata,
           (unsigned)(uintptr_t)&_sidata);
    printf("[BOOT] .bss         = 0x%08x..0x%08x  (zeroed)\n",
           (unsigned)(uintptr_t)&_sbss, (unsigned)(uintptr_t)&_ebss);
    printf("[BOOT] .text ends   = 0x%08x\n", (unsigned)(uintptr_t)&_etext);
    printf("[BOOT] SCB_VTOR     = 0x%08x\n", REG32(SCB_VTOR));
    printf("[BOOT] UART0        = 0x%08x, BAUDDIV=%u (%u baud)\n",
           (unsigned)UART0_BASE, REG32(UART0_BASE + UART_BAUDDIV),
           (unsigned)UART_BAUD);
    printf("[BOOT] semihosting  : not used (no BKPT 0xAB in this image)\n");
}

static const char *verdict_text(emulator_verdict_t v)
{
    switch (v) {
    case ENV_EMULATOR:     return "EMULATOR (QEMU)";
    case ENV_REAL_CHIP:    return "REAL SILICON";
    default:               return "INCONCLUSIVE";
    }
}

int main(void)
{
    check_result_t checks[3];
    emulator_verdict_t verdict;

    banner();
    boot_trace();

    printf("\n[RUN] environment detection\n\n");

    detect_check_exec_rate(&checks[0]);
    checks[0].name = "execution rate";

    detect_check_debug_block(&checks[1]);
    checks[1].name = "debug block";

    detect_check_address_decode(&checks[2]);
    checks[2].name = "address decode";

    printf("\n");
    detect_fingerprint();

    printf("\n[SUM] per-check verdicts\n");
    for (int i = 0; i < 3; i++) {
        printf("      %-16s : %-11s (observed 0x%08x)\n",
               checks[i].name, detect_verdict_name(checks[i].verdict),
               checks[i].observed);
        printf("      %-16s   expected on real AN385 = 0x%08x, "
               "on QEMU = 0x%08x\n", "", checks[i].expected_real,
               checks[i].expected_emu);
    }

    verdict = detect_conclude(checks, 3);

    printf("\n");
    printf("==============================================================\n");
    printf(" VERDICT: %s\n", verdict_text(verdict));
    printf("==============================================================\n");

    if (verdict == ENV_EMULATOR)
        printf(" The independent checks agree: this is a software model.\n"
               " No ARMv7-M core retires more than one instruction per cycle,\n"
               " a real M3 latches DEMCR.TRCENA and runs DWT_CYCCNT, and an\n"
               " unmapped address must raise a BusFault instead of reading 0.\n\n");

    printf(" done - halting (send SIGINT / Ctrl-C to leave QEMU)\n\n");
    halt_forever();
    return 0;
}
