/* ==========================================================================
 *  console.c  --  a very small printf implementation
 *
 *  Linking against newlib would drag in a C runtime we are not allowed to
 *  use (and would silently give us semihosting based syscalls), so the few
 *  formatting features this firmware needs are implemented here by hand.
 *
 *  Supported:  %d %i %u %x %X %c %s %p %%   with optional
 *              '-' (left justify), '0' (zero pad), and a decimal width.
 *              'l' / 'z' size modifiers are accepted for 32 bit values.
 * ========================================================================== */
#include "console.h"
#include "uart.h"
#include <stdarg.h>
#include <stdint.h>

typedef void (*putc_fn)(char);
static putc_fn s_putc = uart_putc;

void console_set_putc(putc_fn fn)
{
    s_putc = (fn != 0) ? fn : uart_putc;
}

static void emit(char c)
{
    s_putc(c);
}

static int utoa(uint32_t value, uint32_t base, int upper, char *buf)
{
    static const char lower_digits[] = "0123456789abcdef";
    static const char upper_digits[] = "0123456789ABCDEF";
    const char *digits = upper ? upper_digits : lower_digits;
    int n = 0;

    if (value == 0u) {
        buf[n++] = '0';
        return n;
    }
    while (value != 0u) {
        buf[n++] = digits[value % base];
        value /= base;
    }
    return n;
}

static int format_core(const char *fmt, va_list ap)
{
    int written = 0;
    char numbuf[32];

    while (*fmt != '\0') {
        if (*fmt != '%') {
            emit(*fmt++);
            written++;
            continue;
        }
        fmt++;                                   /* consume '%'              */

        int left_justify = 0;
        int zero_pad = 0;

        for (;;) {                               /* flags                    */
            if (*fmt == '-') { left_justify = 1; fmt++; }
            else if (*fmt == '0') { zero_pad = 1; fmt++; }
            else if (*fmt == '+' || *fmt == ' ') { fmt++; }
            else if (*fmt == '#') { fmt++; }
            else break;
        }

        int width = 0;
        while (*fmt >= '0' && *fmt <= '9') {     /* width                    */
            width = width * 10 + (*fmt - '0');
            fmt++;
        }

        while (*fmt == 'l' || *fmt == 'z' || *fmt == 'h')
            fmt++;                               /* length modifiers ignored */

        int negative = 0;
        int is_pointer = 0;
        int n = 0;
        uint32_t uval = 0;

        switch (*fmt) {
        case 'd':
        case 'i': {
            int32_t v = va_arg(ap, int32_t);
            if (v < 0) {
                negative = 1;
                uval = (uint32_t)(-(int64_t)v);
            } else {
                uval = (uint32_t)v;
            }
            n = utoa(uval, 10u, 0, numbuf);
            break;
        }
        case 'u':
            uval = va_arg(ap, uint32_t);
            n = utoa(uval, 10u, 0, numbuf);
            break;
        case 'x':
            uval = va_arg(ap, uint32_t);
            n = utoa(uval, 16u, 0, numbuf);
            break;
        case 'X':
            uval = va_arg(ap, uint32_t);
            n = utoa(uval, 16u, 1, numbuf);
            break;
        case 'p':
            uval = (uint32_t)va_arg(ap, void *);
            n = utoa(uval, 16u, 0, numbuf);
            is_pointer = 1;
            break;
        case 'c':
            numbuf[n++] = (char)va_arg(ap, int);
            break;
        case 's': {
            const char *s = va_arg(ap, const char *);
            if (s == 0)
                s = "(null)";
            int len = 0;
            while (s[len] != '\0')
                len++;
            int pad = (width > len) ? width - len : 0;
            if (!left_justify)
                for (int i = 0; i < pad; i++) { emit(' '); written++; }
            for (int i = 0; i < len; i++) { emit(s[i]); written++; }
            if (left_justify)
                for (int i = 0; i < pad; i++) { emit(' '); written++; }
            fmt++;
            continue;
        }
        case '%':
            emit('%');
            written++;
            fmt++;
            continue;
        case '\0':
            /* trailing '%' at end of string: print it literally */
            emit('%');
            written++;
            continue;
        default:
            /* unknown conversion: echo it so bugs are visible */
            emit('%');
            emit(*fmt);
            written += 2;
            fmt++;
            continue;
        }

        /* numeric conversions: emit sign, padding and the digits */
        int digits = n;
        int pad = 0;

        if (negative)
            digits++;
        if (is_pointer)
            digits += 2;
        if (width > digits)
            pad = width - digits;

        if (!left_justify) {
            if (negative) { emit('-'); written++; }
            if (is_pointer) { emit('0'); emit('x'); written += 2; }
            for (int i = 0; i < pad; i++) {
                emit(zero_pad ? '0' : ' ');
                written++;
            }
        } else {
            if (negative) { emit('-'); written++; }
            if (is_pointer) { emit('0'); emit('x'); written += 2; }
        }

        /* digits were collected least significant first */
        for (int i = n - 1; i >= 0; i--) {
            emit(numbuf[i]);
            written++;
        }

        if (left_justify)
            for (int i = 0; i < pad; i++) { emit(' '); written++; }

        fmt++;
    }

    return written;
}

int printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = format_core(fmt, ap);
    va_end(ap);
    return n;
}

int puts(const char *s)
{
    while (*s)
        s_putc(*s++);
    s_putc('\n');
    return 0;
}
