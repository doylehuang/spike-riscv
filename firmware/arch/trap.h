#ifndef ARCH_TRAP_H
#define ARCH_TRAP_H

#include <stdint.h>

typedef void (*irq_callback_t)(uint64_t hartid, uint32_t irq_id);

void trap_register_timer_cb(irq_callback_t cb);
void trap_register_soft_cb(irq_callback_t cb);
void trap_register_ext_cb(uint32_t irq_id, irq_callback_t cb);

#endif /* ARCH_TRAP_H */
