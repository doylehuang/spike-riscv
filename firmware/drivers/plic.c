#include "drivers/plic.h"
#include "drivers/platform.h"

#define PLIC_PRIORITY_OFFSET   0x000000UL
#define PLIC_ENABLE_OFFSET     0x002000UL
#define PLIC_ENABLE_STRIDE     0x000080UL
#define PLIC_CONTEXT_OFFSET    0x200000UL
#define PLIC_CONTEXT_STRIDE    0x001000UL
#define PLIC_THRESHOLD_OFF     0x000000UL
#define PLIC_CLAIM_OFF         0x000004UL

void plic_init_hart(uint64_t hartid) {
    uint32_t ctx = plic_m_context(hartid);
    /* Clear enable word 0 (IRQs 0..31) and set priority threshold = 0 */
    mmio_write32(PLIC_BASE + PLIC_ENABLE_OFFSET + (uintptr_t)ctx * PLIC_ENABLE_STRIDE, 0U);
    mmio_write32(PLIC_BASE + PLIC_CONTEXT_OFFSET + (uintptr_t)ctx * PLIC_CONTEXT_STRIDE + PLIC_THRESHOLD_OFF, 0U);
}

void plic_set_priority(uint32_t irq_id, uint32_t prio) {
    mmio_write32(PLIC_BASE + PLIC_PRIORITY_OFFSET + (uintptr_t)irq_id * 4UL, prio);
}

void plic_enable_irq(uint64_t hartid, uint32_t irq_id) {
    uint32_t ctx = plic_m_context(hartid);
    uintptr_t addr = PLIC_BASE + PLIC_ENABLE_OFFSET
                   + (uintptr_t)ctx * PLIC_ENABLE_STRIDE
                   + (uintptr_t)(irq_id / 32U) * 4UL;
    uint32_t val = mmio_read32(addr);
    val |= (1U << (irq_id % 32U));
    mmio_write32(addr, val);
}

void plic_disable_irq(uint64_t hartid, uint32_t irq_id) {
    uint32_t ctx = plic_m_context(hartid);
    uintptr_t addr = PLIC_BASE + PLIC_ENABLE_OFFSET
                   + (uintptr_t)ctx * PLIC_ENABLE_STRIDE
                   + (uintptr_t)(irq_id / 32U) * 4UL;
    uint32_t val = mmio_read32(addr);
    val &= ~(1U << (irq_id % 32U));
    mmio_write32(addr, val);
}

uint32_t plic_claim(uint64_t hartid) {
    uint32_t ctx = plic_m_context(hartid);
    return mmio_read32(PLIC_BASE + PLIC_CONTEXT_OFFSET
                       + (uintptr_t)ctx * PLIC_CONTEXT_STRIDE + PLIC_CLAIM_OFF);
}

void plic_complete(uint64_t hartid, uint32_t irq_id) {
    uint32_t ctx = plic_m_context(hartid);
    mmio_write32(PLIC_BASE + PLIC_CONTEXT_OFFSET
                 + (uintptr_t)ctx * PLIC_CONTEXT_STRIDE + PLIC_CLAIM_OFF, irq_id);
}
