#include "lib/printf.h"
#include "lib/spinlock.h"
#include "drivers/uart.h"

#include <stdint.h>
#include <stddef.h>

static spinlock_t g_print_lock = SPINLOCK_INIT;

static void print_char(char c) {
    if (c == '\n') {
        uart_putc('\r');
    }
    uart_putc(c);
}

static void print_str(const char *s, int width, char pad) {
    if (!s) s = "(null)";
    int len = 0;
    while (s[len]) len++;
    while (len < width) {
        print_char(pad);
        width--;
    }
    while (*s) {
        print_char(*s++);
    }
}

static void print_uint(uint64_t val, int base, int upper, int width, char pad) {
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char buf[32];
    int i = 0;
    if (val == 0) {
        buf[i++] = '0';
    } else {
        while (val > 0) {
            buf[i++] = digits[val % (uint64_t)base];
            val /= (uint64_t)base;
        }
    }
    while (i < width) {
        print_char(pad);
        width--;
    }
    while (i > 0) {
        print_char(buf[--i]);
    }
}

static void print_int(int64_t val, int width, char pad) {
    if (val < 0) {
        print_char('-');
        if (width > 0) width--;
        print_uint((uint64_t)(-val), 10, 0, width, pad);
    } else {
        print_uint((uint64_t)val, 10, 0, width, pad);
    }
}

void kprintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);

    spin_lock(&g_print_lock);

    while (*fmt) {
        if (*fmt != '%') {
            print_char(*fmt++);
            continue;
        }
        fmt++;

        char pad = ' ';
        int width = 0;
        int is_long = 0;

        if (*fmt == '0') {
            pad = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }
        while (*fmt == 'l') {
            is_long++;
            fmt++;
        }

        switch (*fmt) {
            case 'c':
                print_char((char)va_arg(ap, int));
                break;
            case 's':
                print_str(va_arg(ap, const char *), width, pad);
                break;
            case 'd':
            case 'i': {
                int64_t v = is_long ? va_arg(ap, int64_t) : (int64_t)va_arg(ap, int);
                print_int(v, width, pad);
                break;
            }
            case 'u': {
                uint64_t v = is_long ? va_arg(ap, uint64_t) : (uint64_t)va_arg(ap, unsigned int);
                print_uint(v, 10, 0, width, pad);
                break;
            }
            case 'x':
            case 'X': {
                uint64_t v = is_long ? va_arg(ap, uint64_t) : (uint64_t)va_arg(ap, unsigned int);
                print_uint(v, 16, (*fmt == 'X'), width, pad);
                break;
            }
            case 'p': {
                uint64_t v = (uint64_t)(uintptr_t)va_arg(ap, void *);
                print_str("0x", 0, ' ');
                print_uint(v, 16, 0, 16, '0');
                break;
            }
            case '%':
                print_char('%');
                break;
            default:
                print_char('%');
                print_char(*fmt);
                break;
        }
        if (*fmt) fmt++;
    }

    spin_unlock(&g_print_lock);
    va_end(ap);
}
