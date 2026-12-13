/* ==========================================================================
 *  mps2_an385.h  --  the handful of memory mapped addresses we need
 *
 *  Everything here is typed by hand from the ARM MPS2 documentation and the
 *  ARMv7-M architecture reference manual. No vendor header is used, which is
 *  one of the explicit requirements of the exercise.
 * ========================================================================== */
#ifndef MPS2_AN385_H
#define MPS2_AN385_H

#include <stdint.h>

#define REG32(addr)   (*(volatile uint32_t *)(uintptr_t)(addr))
#define REG8(addr)    (*(volatile uint8_t  *)(uintptr_t)(addr))

/* ---------------- board clocks ------------------------------------------ */
/* The AN385 FPGA image runs SYSCLK and the SysTick reference clock at
 * 25 MHz.  Both values are also what QEMU's mps2-an385 machine programs
 * (SYSCLK_FRQ / REFCLK_FRQ in hw/arm/mps2.c).                              */
#define SYSCLK_HZ            25000000u
#define REFCLK_HZ            25000000u

/* ---------------- CMSDK APB UART0 --------------------------------------- */
/* Register offsets from the CMSDK APB UART programmers model.              */
#define UART0_BASE           0x40004000u

#define UART_DATA            0x00u   /* TX write / RX read                  */
#define UART_STATE           0x04u   /* status                              */
#define UART_CTRL            0x08u   /* control                             */
#define UART_INTSTATUS       0x0Cu   /* interrupt status                    */
#define UART_BAUDDIV         0x10u   /* baud rate divisor                   */

/* STATE bits */
#define UART_STATE_TXFULL    (1u << 0)
#define UART_STATE_RXFULL    (1u << 1)
#define UART_STATE_TXOVERRUN (1u << 2)
#define UART_STATE_RXOVERRUN (1u << 3)

/* CTRL bits */
#define UART_CTRL_TXEN       (1u << 0)
#define UART_CTRL_RXEN       (1u << 1)
#define UART_CTRL_TXIRQEN    (1u << 7)
#define UART_CTRL_RXIRQEN    (1u << 8)

#define UART_BAUD           115200u
/* UARTCLK / (16 * baud) = 25e6 / (16 * 115200) = 13.56 -> 14              */
#define UART_BAUDDIV_VALUE  ((SYSCLK_HZ + (16u * UART_BAUD) / 2u) / (16u * UART_BAUD))

/* ---------------- ARMv7-M system control space -------------------------- */
#define SCS_BASE             0xE000E000u

/* System Control Block (SCB) */
#define SCB_CPUID            (SCS_BASE + 0x0D00u)
#define SCB_ICSR             (SCS_BASE + 0x0D04u)
#define SCB_VTOR             (SCS_BASE + 0x0D08u)
#define SCB_AIRCR            (SCS_BASE + 0x0D0Cu)
#define SCB_SCR              (SCS_BASE + 0x0D10u)
#define SCB_CCR              (SCS_BASE + 0x0D14u)
#define SCB_SHPR1            (SCS_BASE + 0x0D18u)
#define SCB_SHCSR            (SCS_BASE + 0x0D24u)
#define SCB_CFSR             (SCS_BASE + 0x0D28u)
#define SCB_HFSR             (SCS_BASE + 0x0D2Cu)
#define SCB_DFSR             (SCS_BASE + 0x0D30u)
#define SCB_MMFAR            (SCS_BASE + 0x0D34u)
#define SCB_BFAR             (SCS_BASE + 0x0D38u)
#define SCB_AFSR             (SCS_BASE + 0x0D3Cu)

/* CFSR is a union of three sub registers */
#define CFSR_MMFSR           (SCS_BASE + 0x0D28u)
#define CFSR_BFSR            (SCS_BASE + 0x0D29u)
#define CFSR_UFSR            (SCS_BASE + 0x0D2Au)

/* Memory Protection Unit -- optional on Cortex-M3, this is check no. 1 */
#define MPU_TYPE             (SCS_BASE + 0x0D90u)
#define MPU_CTRL             (SCS_BASE + 0x0D94u)
#define MPU_RNR              (SCS_BASE + 0x0D98u)
#define MPU_RBAR             (SCS_BASE + 0x0D9Cu)
#define MPU_RASR             (SCS_BASE + 0x0DA0u)
#define MPU_RASR_A1          (SCS_BASE + 0x0DA4u)

/* NVIC */
#define NVIC_ICTR            (SCS_BASE + 0x0004u)
#define NVIC_ISER            (SCS_BASE + 0x0100u)
#define NVIC_IPR             (SCS_BASE + 0x0400u)

/* SysTick */
#define SYST_CSR             (SCS_BASE + 0x0010u)
#define SYST_RVR             (SCS_BASE + 0x0014u)
#define SYST_CVR             (SCS_BASE + 0x0018u)
#define SYST_CALIB           (SCS_BASE + 0x001Cu)

#define SYST_CSR_ENABLE      (1u << 0)
#define SYST_CSR_TICKINT     (1u << 1)
#define SYST_CSR_CLKSOURCE   (1u << 2)

/* Data Watchpoint and Trace block.  Part of the optional debug extension,
 * physically at 0xE0001000, i.e. *outside* the 4 KiB SCS window that the
 * NVIC decodes.  This is check no. 3.                                      */
#define DWT_CTRL             0xE0001000u
#define DWT_CYCCNT           0xE0001004u
#define DEMCR                0xE000EDFCu

/* ---------------- CMSDK APB timers -------------------------------------- */
#define TIMER0_BASE          0x40000000u
#define TIMER1_BASE          0x40001000u
#define DUALTIMER_BASE       0x40002000u

/* ---------------- MPS2 board control ------------------------------------ */
#define FPGAIO_BASE          0x40028000u   /* LEDs, buttons, 1 Hz counter     */
#define FPGAIO_LED           0x00u
#define FPGAIO_BUTTON        0x04u
#define SCC_BASE             0x4002F000u   /* serial configuration controller */
#define SCC_ID               0x000u
#define SCC_CFG_REG1         0x004u
#define SCC_CFG_REG2         0x008u
#define SCC_SW               (0x4002F000u + 0x100u)

/* AHB GPIO block: present on the real AN385, deliberately left out of
 * QEMU's mps2-an385 model (see hw/arm/mps2.c, "cmsdk-ahb-gpio").          */
#define AHB_GPIO0_BASE       0x40010000u
#define AHB_GPIO0_DATA       (AHB_GPIO0_BASE + 0x000u)
#define AHB_GPIO0_DATAOUT    (AHB_GPIO0_BASE + 0x004u)

#endif /* MPS2_AN385_H */
