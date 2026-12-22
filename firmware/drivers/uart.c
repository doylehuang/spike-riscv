#include "drivers/uart.h"
#include "drivers/platform.h"

/* NS16550A register offsets (reg-shift = 0, reg-io-width = 1) */
#define UART_RBR  0x00  /* Receive Buffer Register (RO, DLAB=0) */
#define UART_THR  0x00  /* Transmit Holding Register (WO, DLAB=0) */
#define UART_DLL  0x00  /* Divisor Latch Low (RW, DLAB=1) */
#define UART_IER  0x01  /* Interrupt Enable Register (RW, DLAB=0) */
#define UART_DLM  0x01  /* Divisor Latch High (RW, DLAB=1) */
#define UART_IIR  0x02  /* Interrupt Identification Register (RO) */
#define UART_FCR  0x02  /* FIFO Control Register (WO) */
#define UART_LCR  0x03  /* Line Control Register (RW) */
#define UART_MCR  0x04  /* Modem Control Register (RW) */
#define UART_LSR  0x05  /* Line Status Register (RO) */
#define UART_MSR  0x06  /* Modem Status Register (RO) */
#define UART_SCR  0x07  /* Scratch Register (RW) */

#define LCR_8N1      0x03
#define LCR_DLAB     0x80
#define FCR_FIFO_EN  0x07  /* Enable & clear RX/TX FIFOs */
#define LSR_DR       0x01  /* Data Ready */
#define LSR_THRE     0x20  /* Transmit Holding Register Empty */
#define IER_RX_AVAIL 0x01  /* Received Data Available Interrupt */
#define MCR_DTR_RTS  0x03

void uart_init(void) {
    /* Disable interrupts */
    mmio_write8(UART0_BASE + UART_IER, 0x00);

    /* Set baud rate divisor (DLAB = 1) */
    mmio_write8(UART0_BASE + UART_LCR, LCR_DLAB);
    mmio_write8(UART0_BASE + UART_DLL, 0x01);
    mmio_write8(UART0_BASE + UART_DLM, 0x00);

    /* 8 data bits, no parity, 1 stop bit (8N1), DLAB = 0 */
    mmio_write8(UART0_BASE + UART_LCR, LCR_8N1);

    /* Enable and clear FIFOs */
    mmio_write8(UART0_BASE + UART_FCR, FCR_FIFO_EN);

    /* Set DTR/RTS */
    mmio_write8(UART0_BASE + UART_MCR, MCR_DTR_RTS);
}

void uart_putc(char c) {
    while ((mmio_read8(UART0_BASE + UART_LSR) & LSR_THRE) == 0) {
        /* wait for TX holding register empty */
    }
    mmio_write8(UART0_BASE + UART_THR, (uint8_t)c);
}

void uart_puts(const char *s) {
    while (*s) {
        if (*s == '\n') {
            uart_putc('\r');
        }
        uart_putc(*s++);
    }
}

int uart_getc_nonblock(void) {
    if (mmio_read8(UART0_BASE + UART_LSR) & LSR_DR) {
        return (int)mmio_read8(UART0_BASE + UART_RBR);
    }
    return -1;
}

void uart_enable_rx_irq(int enable) {
    uint8_t ier = mmio_read8(UART0_BASE + UART_IER);
    if (enable) {
        ier |= IER_RX_AVAIL;
    } else {
        ier &= (uint8_t)(~IER_RX_AVAIL);
    }
    mmio_write8(UART0_BASE + UART_IER, ier);
}

uint8_t uart_read_lsr(void) {
    return mmio_read8(UART0_BASE + UART_LSR);
}

uint8_t uart_read_iir(void) {
    return mmio_read8(UART0_BASE + UART_IIR);
}

int uart_self_test_loopback(void) {
    /* Verify NS16550A scratch register R/W integrity */
    const uint8_t patterns[3] = { 0x5A, 0xA5, 0x3C };
    for (int i = 0; i < 3; ++i) {
        mmio_write8(UART0_BASE + UART_SCR, patterns[i]);
        if (mmio_read8(UART0_BASE + UART_SCR) != patterns[i]) {
            return -1;
        }
    }
    return 0;
}
