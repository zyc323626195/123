#ifndef DETECTION_H
#define DETECTION_H

#include <stdint.h>

typedef enum {
    CHECK_INCONCLUSIVE = 0,
    CHECK_SAYS_EMULATOR,
    CHECK_SAYS_HARDWARE
} check_verdict_t;

typedef struct {
    const char     *name;
    check_verdict_t verdict;
    uint32_t        raw[4];
    int             n_raw;
    uint32_t        observed;
    uint32_t        expected_real;
    uint32_t        expected_emu;
} check_result_t;

typedef enum {
    ENV_INCONCLUSIVE = 0,
    ENV_EMULATOR,
    ENV_REAL_CHIP
} emulator_verdict_t;

/* the three independent checks */
void detect_check_exec_rate(check_result_t *r);       /* CHECK 1 */
void detect_check_debug_block(check_result_t *r);      /* CHECK 2 */
void detect_check_address_decode(check_result_t *r);   /* CHECK 3 */

/* informational dump, does not take part in the verdict */
void detect_fingerprint(void);

const char        *detect_verdict_name(check_verdict_t v);
emulator_verdict_t detect_conclude(const check_result_t *checks, int n);

#endif /* DETECTION_H */
