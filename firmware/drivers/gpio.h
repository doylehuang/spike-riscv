#ifndef DRIVERS_GPIO_H
#define DRIVERS_GPIO_H

#include <stdint.h>

void     gpio_set_dir(uint32_t dir_mask);
void     gpio_write(uint32_t val);
uint32_t gpio_read(void);
void     gpio_set_loopback(int enable);
void     gpio_set_ext_in(uint32_t val);
void     gpio_enable_irq(uint32_t pin_mask);
uint32_t gpio_read_irq_stat(void);
void     gpio_clear_irq_stat(uint32_t mask);

#endif /* DRIVERS_GPIO_H */
