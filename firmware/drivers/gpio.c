#include "drivers/gpio.h"
#include "drivers/platform.h"

#define GPIO_REG_DIR      0x00UL
#define GPIO_REG_DATA_OUT 0x04UL
#define GPIO_REG_DATA_IN  0x08UL
#define GPIO_REG_EXT_IN   0x0CUL
#define GPIO_REG_CTRL     0x10UL
#define GPIO_REG_IRQ_EN   0x14UL
#define GPIO_REG_IRQ_STAT 0x18UL

void gpio_set_dir(uint32_t dir_mask) {
    mmio_write32(GPIO0_BASE + GPIO_REG_DIR, dir_mask);
}

void gpio_write(uint32_t val) {
    mmio_write32(GPIO0_BASE + GPIO_REG_DATA_OUT, val);
}

uint32_t gpio_read(void) {
    return mmio_read32(GPIO0_BASE + GPIO_REG_DATA_IN);
}

void gpio_set_loopback(int enable) {
    mmio_write32(GPIO0_BASE + GPIO_REG_CTRL, enable ? 1U : 0U);
}

void gpio_set_ext_in(uint32_t val) {
    mmio_write32(GPIO0_BASE + GPIO_REG_EXT_IN, val);
}

void gpio_enable_irq(uint32_t pin_mask) {
    mmio_write32(GPIO0_BASE + GPIO_REG_IRQ_EN, pin_mask);
}

uint32_t gpio_read_irq_stat(void) {
    return mmio_read32(GPIO0_BASE + GPIO_REG_IRQ_STAT);
}

void gpio_clear_irq_stat(uint32_t mask) {
    mmio_write32(GPIO0_BASE + GPIO_REG_IRQ_STAT, mask);
}
