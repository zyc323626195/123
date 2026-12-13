/* ==========================================================================
 *  detection.c  --  "am I running on the emulator or on real silicon?"
 *
 *  Three independent checks.  Every one of them was validated against what
 *  QEMU actually returns (see docs/03-run-results.md) and against the QEMU
 *  source; two earlier candidate checks were dropped because they turned out
 *  not to discriminate at all (docs/05-failed-attempts.md).
 *
 *   CHECK 1  execution rate  -- an ARMv7-M core retires at most one
 *            instruction per clock cycle.  We measure how many instructions
 *            the "CPU" really executed during a known interval of wall clock
 *            time (SysTick, calibrated by its own CALIB register) and compare
 *            it with the number of 25 MHz SYSCLK cycles that fit in that
 *            interval.  More than one instruction per cycle is impossible.
 *
 *   CHECK 2  debug extension -- the DWT/ITM block is an architectural part of
 *            the Cortex-M3 debug extension: DEMCR.TRCENA and
 *            DWT_CTRL.CYCCNTENA are read/write latches and DWT_CYCCNT is a
 *            free running cycle counter.  A model that does not implement the
 *            block simply drops the writes and always reads 0.
 *
 *   CHECK 3  address decoding -- on real silicon an access to an address that
 *            no device decodes raises a precise BusFault.  If such an access
 *            quietly returns 0, the memory map is being provided by something
 *            that answers everything - a model.
 *
 *  All raw register values are printed, so the verdict can be audited.
 * ========================================================================== */
#include "detection.h"
#include "console.h"
#include "faults.h"
#include "mps2_an385.h"

#define LOOP_ITERS   100000u   /* 2 instructions per iteration            */
#define INSTRUCTIONS (LOOP_ITERS * 2u)

static void print_raw(const char *label, uint32_t value)
{
    printf("      raw  %-30s = 0x%08x\n", label, value);
}

static const char *yes_no(int v) { return v ? "yes" : "no"; }

/* The loop under test: SUBS + BNE, i.e. exactly two instructions per
 * iteration.  volatile asm so the optimiser cannot delete it.             */
static void run_bench_loop(void)
{
    uint32_t n = LOOP_ITERS;
    __asm volatile("1: subs %0, %0, #1\n\t"
                   "   bne  1b\n\t"
                   : "+r"(n)
                   :
                   : "cc");
}

/* =========================================================================
 * CHECK 1 - execution rate
 * ========================================================================= */
void detect_check_exec_rate(check_result_t *r)
{
    uint32_t calib    = REG32(SYST_CALIB);
    uint32_t tenms    = calib & 0x00FFFFFFu;          /* CALIB.TENMS       */
    uint32_t noref    = (calib >> 31) & 1u;

    /* The CALIB register states how many reference clock cycles make 10 ms,
     * so the firmware can derive the reference frequency instead of assuming
     * one: refclk = (TENMS + 1) * 100 Hz.                                 */
    uint32_t refclk_hz = (tenms + 1u) * 100u;
    if (noref || tenms == 0u)
        refclk_hz = 1000000u;                         /* documented fallback */

    /* Start SysTick from a known state: processor clock, no interrupt. */
    REG32(SYST_CSR) = 0u;
    REG32(SYST_RVR) = 0x00FFFFFFu;
    REG32(SYST_CVR) = 0u;
    REG32(SYST_CSR) = SYST_CSR_CLKSOURCE | SYST_CSR_ENABLE;
    __asm volatile("dsb" ::: "memory");

    /* Five runs.  Real silicon is deterministic, so the spread is ~0; a host
     * interpreter shows a spread driven by its own scheduling.  The fastest
     * run (fewest ticks) is the least disturbed estimate of the core speed. */
#define RUNS 5
    uint32_t samples[RUNS];
    uint32_t best_cycles = 0xFFFFFFFFu;
    uint32_t min_t = 0xFFFFFFFFu, max_t = 0u;
    uint32_t start = 0, end = 0, ticks = 0;

    for (int i = 0; i < RUNS; i++) {
        start = REG32(SYST_CVR);
        run_bench_loop();
        end = REG32(SYST_CVR);

        ticks = (start >= end) ? (start - end)
                               : (0x00FFFFFFu - end + start + 1u);

        /* convert reference ticks into 25 MHz SYSCLK cycles without 64 bit
         * arithmetic: the ratio of the two board clocks is a small integer */
        uint32_t ratio = (refclk_hz != 0u) ? (SYSCLK_HZ / refclk_hz) : 1u;
        if (ratio == 0u)
            ratio = 1u;

        uint32_t cycles = ticks * ratio;
        samples[i] = ticks;
        if (cycles < best_cycles)
            best_cycles = cycles;
        if (ticks < min_t)
            min_t = ticks;
        if (ticks > max_t)
            max_t = ticks;
    }
    REG32(SYST_CSR) = 0u;

    uint32_t ipc_milli = (best_cycles != 0u)
                             ? (INSTRUCTIONS * 1000u) / best_cycles
                             : 0xFFFFFFFFu;

    r->raw[0] = calib;
    r->raw[1] = ticks;
    r->raw[2] = best_cycles;
    r->raw[3] = ipc_milli;
    r->n_raw = 4;

    printf("   [CHECK 1] execution rate probe\n");
    print_raw("SYST_CALIB", calib);
    printf("      decoded  CALIB.TENMS       = %u\n", tenms);
    printf("      decoded  reference clock   = %u Hz\n", refclk_hz);
    print_raw("SYST_CVR start (last run)", start);
    print_raw("SYST_CVR end (last run)", end);
    printf("      reference ticks per run   :");
    for (int i = 0; i < RUNS; i++)
        printf(" %u", samples[i]);
    printf("\n");
    printf("      run-to-run spread         : %u/%u ticks (%u.%02u%%)\n",
           max_t - min_t, min_t,
           (min_t != 0u) ? ((max_t - min_t) * 100u) / min_t : 0u,
           (min_t != 0u) ? (((max_t - min_t) * 10000u) / min_t) % 100u : 0u);
    print_raw("best run in SYSCLK cycles", best_cycles);
    printf("      work         : %u instructions (%u iterations x 2)\n",
           (unsigned)INSTRUCTIONS, (unsigned)LOOP_ITERS);
    printf("      measured     : %u.%03u instructions per SYSCLK cycle\n",
           ipc_milli / 1000u, ipc_milli % 1000u);

    if (ipc_milli > 1000u) {
        printf("      -> IMPOSSIBLE on silicon: an ARMv7-M core retires at\n");
        printf("         most 1 instruction per SYSCLK cycle, measured %u.%03u\n",
               ipc_milli / 1000u, ipc_milli % 1000u);
        printf("         i.e. the emulated core is %u.%03ux faster than the\n",
               ipc_milli / 1000u, ipc_milli % 1000u);
        printf("         25 MHz clock it claims to run from\n");
        printf("         (and a real core is deterministic: 0%% spread, not "
               "%u.%02u%%)\n",
               (min_t != 0u) ? ((max_t - min_t) * 100u) / min_t : 0u,
               (min_t != 0u) ? (((max_t - min_t) * 10000u) / min_t) % 100u : 0u);
        r->verdict = CHECK_SAYS_EMULATOR;
    } else {
        printf("      -> plausible: at most one instruction per cycle\n");
        r->verdict = CHECK_SAYS_HARDWARE;
    }
    r->observed = ipc_milli;
    r->expected_real = 500u;      /* ~0.5 IPC for this loop on a real M3   */
    r->expected_emu  = 0xFFFFFFFFu;
}

/* =========================================================================
 * CHECK 2 - debug extension (DWT / DEMCR)
 * ========================================================================= */
void detect_check_debug_block(check_result_t *r)
{
    uint32_t demcr_before = REG32(DEMCR);

    REG32(DEMCR) = demcr_before | 0x01000000u;        /* TRCENA            */
    __asm volatile("dsb" ::: "memory");
    uint32_t demcr_after = REG32(DEMCR);

    uint32_t dwt_before = REG32(DWT_CTRL);
    REG32(DWT_CTRL) = dwt_before | 0x00000001u;       /* CYCCNTENA         */
    __asm volatile("dsb" ::: "memory");
    uint32_t dwt_after = REG32(DWT_CTRL);

    REG32(DWT_CYCCNT) = 0u;
    __asm volatile("dsb" ::: "memory");

    /* burn a few hundred thousand cycles' worth of instructions */
    for (volatile uint32_t i = 0; i < 20000u; i++)
        ;
    uint32_t cyccnt = REG32(DWT_CYCCNT);

    r->raw[0] = demcr_after;
    r->raw[1] = dwt_after;
    r->raw[2] = cyccnt;
    r->n_raw = 3;

    printf("   [CHECK 2] debug extension probe (DEMCR / DWT)\n");
    print_raw("DEMCR before", demcr_before);
    print_raw("DEMCR after (|TRCENA)", demcr_after);
    print_raw("DWT_CTRL after (|CYCCNTENA)", dwt_after);
    print_raw("DWT_CYCCNT after busy loop", cyccnt);
    printf("      TRCENA latched      = %s\n", yes_no((demcr_after & 0x01000000u) != 0u));
    printf("      CYCCNTENA latched   = %s\n", yes_no((dwt_after & 1u) != 0u));
    printf("      CYCCNT running      = %s\n", yes_no(cyccnt != 0u));

    if ((demcr_after & 0x01000000u) == 0u && (dwt_after & 1u) == 0u && cyccnt == 0u) {
        printf("      -> debug block absent: writes dropped, counter frozen\n");
        printf("         a real Cortex-M3 latches TRCENA/CYCCNTENA and counts\n");
        r->verdict = CHECK_SAYS_EMULATOR;
    } else {
        printf("      -> debug block present and running: consistent with silicon\n");
        r->verdict = CHECK_SAYS_HARDWARE;
    }
    r->observed = cyccnt;
    r->expected_real = 0x00000001u;   /* CYCCNT latched and running (!= 0)  */
    r->expected_emu  = 0x00000000u;
}

/* =========================================================================
 * CHECK 3 - address decoding
 * ========================================================================= */
static int quiet_read(uint32_t addr, uint32_t *out, uint32_t *cfsr, uint32_t *bfar)
{
    uint32_t v = 0, dummy;
    int ok = fault_probe_read(addr, &v);

    if (cfsr)
        *cfsr = ok ? 0u : fault_probe_last_cfsr();
    if (bfar)
        *bfar = ok ? 0u : fault_probe_last_bfar();
    if (out)
        *out = v;
    (void)dummy;
    return ok;
}

void detect_check_address_decode(check_result_t *r)
{
    uint32_t v1 = 0, v2 = 0, cfsr = 0, bfar = 0;

    printf("   [CHECK 3] address decoding probe (unmapped / reserved)\n");

    /* 0x10000000 sits inside the AN385 "RESERVED 2" window: nothing decodes
     * it, so a real core must take a precise BusFault.                     */
    int ok1 = quiet_read(0x10000000u, &v1, &cfsr, &bfar);
    printf("      probe 0x%08x (unmapped)     -> %s",
           0x10000000u, ok1 ? "returned data" : "BUS FAULT (recovered)");
    if (ok1)
        printf(" value=0x%08x", v1);
    else
        printf(" CFSR=0x%08x BFAR=0x%08x", cfsr, bfar);
    printf("\n");

    /* 0x40030000 is QEMU's "RESERVED 4" - modelled by an unimplemented
     * device that answers every read with 0.                              */
    int ok2 = quiet_read(0x40030000u, &v2, &cfsr, &bfar);
    printf("      probe 0x%08x (reserved 4)   -> %s",
           0x40030000u, ok2 ? "returned data" : "BUS FAULT (recovered)");
    if (ok2)
        printf(" value=0x%08x", v2);
    else
        printf(" CFSR=0x%08x BFAR=0x%08x", cfsr, bfar);
    printf("\n");

    r->raw[0] = ok1 ? v1 : 0xFFFFFFFFu;
    r->raw[1] = ok2 ? v2 : 0xFFFFFFFFu;
    r->raw[2] = cfsr;
    r->n_raw = 3;

    if (!ok1 && !ok2) {
        printf("      -> both accesses aborted as real silicon would\n");
        r->verdict = CHECK_SAYS_HARDWARE;
    } else {
        printf("      -> %d of 2 accesses did NOT abort: the memory map is\n",
               (ok1 ? 1 : 0) + (ok2 ? 1 : 0));
        printf("         answered by something that decodes everything\n");
        r->verdict = CHECK_SAYS_EMULATOR;
    }
    r->observed = ok1 ? v1 : 0xFFFFFFFFu;
    r->expected_real = 0xFFFFFFFFu;   /* sentinel: the access faulted       */
    r->expected_emu  = 0x00000000u;
}

/* =========================================================================
 * fingerprint (informational only, no verdict)
 * ========================================================================= */
void detect_fingerprint(void)
{
    printf("   [INFO] environment fingerprint (no judgement, raw registers)\n");
    print_raw("SCB_CPUID", REG32(SCB_CPUID));
    print_raw("SCB_VTOR", REG32(SCB_VTOR));
    print_raw("SCB_CCR", REG32(SCB_CCR));
    print_raw("SCB_SHCSR", REG32(SCB_SHCSR));
    print_raw("NVIC_ICTR", REG32(NVIC_ICTR));
    print_raw("MPU_TYPE", REG32(MPU_TYPE));
    print_raw("MPU_CTRL", REG32(MPU_CTRL));
    print_raw("UART STATE", REG32(UART0_BASE + UART_STATE));
    print_raw("UART CTRL", REG32(UART0_BASE + UART_CTRL));
    print_raw("UART BAUDDIV", REG32(UART0_BASE + UART_BAUDDIV));
    print_raw("FPGAIO LED", REG32(FPGAIO_BASE + FPGAIO_LED));
    print_raw("FPGAIO BUTTON", REG32(FPGAIO_BASE + FPGAIO_BUTTON));
    print_raw("SCC ID", REG32(SCC_BASE + SCC_ID));

    /* CMSDK AHB GPIO is present on the real AN385 and explicitly absent from
     * QEMU's model ("cmsdk-ahb-gpio" unimplemented device). Kept as a
     * fingerprint only: what a real board reads back depends on the pins.   */
    REG32(AHB_GPIO0_DATA) = 0xA5A5A5A5u;
    print_raw("AHB GPIO0 DATA (wrote A5A5A5A5)", REG32(AHB_GPIO0_DATA));

    printf("      note: MPU_TYPE reads 0x%08x here, and QEMU *does* model an\n",
           REG32(MPU_TYPE));
    printf("            8 region MPU - this is why an MPU based check was\n");
    printf("            rejected, see docs/05-failed-attempts.md\n");
}

const char *detect_verdict_name(check_verdict_t v)
{
    switch (v) {
    case CHECK_SAYS_HARDWARE:  return "real chip";
    case CHECK_SAYS_EMULATOR:  return "emulator";
    default:                   return "inconclusive";
    }
}

emulator_verdict_t detect_conclude(const check_result_t *checks, int n)
{
    int emu = 0, hw = 0;

    for (int i = 0; i < n; i++) {
        if (checks[i].verdict == CHECK_SAYS_EMULATOR)
            emu++;
        else if (checks[i].verdict == CHECK_SAYS_HARDWARE)
            hw++;
    }

    if (emu >= 2)
        return ENV_EMULATOR;
    if (hw >= 2 && emu == 0)
        return ENV_REAL_CHIP;
    return ENV_INCONCLUSIVE;
}
