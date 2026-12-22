#ifndef DRIVERS_PLATFORM_H
#define DRIVERS_PLATFORM_H

#include <stdint.h>

/* =========================================================================
 * Spike RISC-V SoC Memory Map
 * ========================================================================= */
#define CLINT_BASE          0x02000000UL
#define PLIC_BASE           0x0C000000UL
#define UART0_BASE          0x10000000UL  /* Spike built-in NS16550A       */

/* Custom Spike MMIO Plugin Peripherals (--extlib=libperipherals.so) */
#define I2C0_BASE           0x40000000UL  /* I2C Master Controller         */
#define MBOX_BASE           0x40001000UL  /* 3-Channel Hardware Mailbox    */
#define GPIO0_BASE          0x40002000UL  /* 32-bit GPIO Controller        */

#define DRAM_BASE           0x80000000UL

/* =========================================================================
 * PLIC External Interrupt Source IDs
 * ========================================================================= */
#define IRQ_UART0           1U
#define IRQ_I2C0            2U
#define IRQ_MBOX_CH0        3U   /* Hart 0 -> Hart 1 IPC                   */
#define IRQ_MBOX_CH1        4U   /* Hart 1 -> Hart 0 IPC                   */
#define IRQ_MBOX_CH2        5U   /* Firmware <-> Hardware Coprocessor RPC  */
#define IRQ_GPIO0           6U

/* Spike CLINT timebase frequency (10 MHz) */
#define CLINT_FREQ_HZ       10000000UL

/* =========================================================================
 * MMIO Access Helpers
 * ========================================================================= */
static inline void mmio_write8(uintptr_t addr, uint8_t val) {
    *(volatile uint8_t *)addr = val;
}

static inline uint8_t mmio_read8(uintptr_t addr) {
    return *(volatile uint8_t *)addr;
}

static inline void mmio_write32(uintptr_t addr, uint32_t val) {
    *(volatile uint32_t *)addr = val;
}

static inline uint32_t mmio_read32(uintptr_t addr) {
    return *(volatile uint32_t *)addr;
}

static inline void mmio_write64(uintptr_t addr, uint64_t val) {
    *(volatile uint64_t *)addr = val;
}

static inline uint64_t mmio_read64(uintptr_t addr) {
    return *(volatile uint64_t *)addr;
}

#endif /* DRIVERS_PLATFORM_H */
