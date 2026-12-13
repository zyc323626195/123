#ifndef UART_H
#define UART_H

void uart_init(void);
void uart_putc(char c);
void uart_puts(const char *s);
int  uart_tx_ready(void);
int  uart_getc_nb(void);   /* returns -1 when the RX FIFO is empty */

#endif /* UART_H */
