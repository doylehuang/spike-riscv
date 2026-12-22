#ifndef DRIVERS_PLIC_H
#define DRIVERS_PLIC_H

#include <stdint.h>

/* PLIC Context for M-mode on Spike: context = hartid * 2 */
static inline uint32_t plic_m_context(uint64_t hartid) {
    return (uint32_t)(hartid * 2UL);
}

void     plic_init_hart(uint64_t hartid);
void     plic_set_priority(uint32_t irq_id, uint32_t prio);
void     plic_enable_irq(uint64_t hartid, uint32_t irq_id);
void     plic_disable_irq(uint64_t hartid, uint32_t irq_id);
uint32_t plic_claim(uint64_t hartid);
void     plic_complete(uint64_t hartid, uint32_t irq_id);

#endif /* DRIVERS_PLIC_H */
