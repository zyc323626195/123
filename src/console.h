#ifndef CONSOLE_H
#define CONSOLE_H

/* Redirect console output (defaults to the UART). Used by the GIF recorder so
 * the same firmware can also write to an in-memory capture buffer. */
typedef void (*console_putc_fn)(char);
void console_set_putc(console_putc_fn fn);

int printf(const char *fmt, ...);
int puts(const char *s);

#endif /* CONSOLE_H */
