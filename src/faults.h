#ifndef FAULTS_H
#define FAULTS_H

#include <stdint.h>

void fatal_halt(void);
void halt_forever(void);

/* Perform one memory read that may fault. Returns 1 on success (and writes
 * the value to *out) or 0 if the access took a fault, which is recovered. */
int fault_probe_read(uint32_t address, uint32_t *out);

uint32_t fault_probe_last_cfsr(void);
uint32_t fault_probe_last_hfsr(void);
uint32_t fault_probe_last_bfar(void);

/* architectural handlers (default implementations in faults.c) */
void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void SVC_Handler(void);
void DebugMon_Handler(void);
void PendSV_Handler(void);
void SysTick_Handler(void);
void Default_Handler(void);

#endif /* FAULTS_H */
