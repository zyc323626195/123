/* ==========================================================================
 *  uart.c  --  CMSDK APB UART0 driver (polled, no interrupts, no semihosting)
 *
 *  The console is the only way this firmware can talk to the outside world,
 *  so it is kept deliberately dumb: blocking polling TX, no DMA, no IRQ.
 * ========================================================================== */
#include "uart.h"
#include "mps2_an385.h"

static int uart_ready;

void uart_init(void)
{
    /* Program the baud rate divisor before enabling the transmitter so the
     * very first character already leaves at the right rate.               */
    REG32(UART0_BASE + UART_BAUDDIV) = UART_BAUDDIV_VALUE;

    /* Enable TX and RX, leave the interrupt enables alone: we poll.        */
    REG32(UART0_BASE + UART_CTRL) = UART_CTRL_TXEN | UART_CTRL_RXEN;

    uart_ready = 1;
}

int uart_tx_ready(void)
{
    /* STATE.TXFULL reads as 1 while the transmit holding register is busy. */
    return (REG32(UART0_BASE + UART_STATE) & UART_STATE_TXFULL) == 0u;
}

void uart_putc(char c)
{
    if (!uart_ready)
        uart_init();

    if (c == '\n') {
        /* Terminals expect CR before LF; doing the translation here keeps
         * every caller free of platform details.                           */
        while (!uart_tx_ready())
            ;
        REG32(UART0_BASE + UART_DATA) = (uint32_t)'\r';
    }

    while (!uart_tx_ready())
        ;
    REG32(UART0_BASE + UART_DATA) = (uint32_t)(uint8_t)c;
}

void uart_puts(const char *s)
{
    while (*s)
        uart_putc(*s++);
}

int uart_getc_nb(void)
{
    /* Only used for the interactive shell; returns -1 when nothing arrived. */
    if ((REG32(UART0_BASE + UART_STATE) & UART_STATE_RXFULL) == 0u)
        return -1;
    return (int)(REG32(UART0_BASE + UART_DATA) & 0xFFu);
}
