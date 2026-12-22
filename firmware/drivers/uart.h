#ifndef DRIVERS_UART_H
#define DRIVERS_UART_H

#include <stdint.h>

/* NS16550A UART Driver (Spike built-in @ 0x10000000) */
void uart_init(void);
void uart_putc(char c);
void uart_puts(const char *s);
int  uart_getc_nonblock(void);
void uart_enable_rx_irq(int enable);
uint8_t uart_read_lsr(void);
uint8_t uart_read_iir(void);

/* Loopback diagnostic helper (uses MCR loopback bit on NS16550A) */
int uart_self_test_loopback(void);

#endif /* DRIVERS_UART_H */
