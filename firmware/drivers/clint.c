#include "drivers/clint.h"
#include "drivers/platform.h"

#define CLINT_MSIP_OFFSET      0x0000UL
#define CLINT_MTIMECMP_OFFSET  0x4000UL
#define CLINT_MTIME_OFFSET     0xBFF8UL

uint64_t clint_get_mtime(void) {
    return mmio_read64(CLINT_BASE + CLINT_MTIME_OFFSET);
}

void clint_set_mtimecmp(uint64_t hartid, uint64_t cmp) {
    mmio_write64(CLINT_BASE + CLINT_MTIMECMP_OFFSET + hartid * 8UL, cmp);
}

void clint_timer_set_delta(uint64_t hartid, uint64_t ticks) {
    clint_set_mtimecmp(hartid, clint_get_mtime() + ticks);
}

void clint_timer_disable(uint64_t hartid) {
    clint_set_mtimecmp(hartid, ~0ULL);
}

void clint_send_ipi(uint64_t target_hartid) {
    mmio_write32(CLINT_BASE + CLINT_MSIP_OFFSET + target_hartid * 4UL, 1U);
}

void clint_clear_ipi(uint64_t hartid) {
    mmio_write32(CLINT_BASE + CLINT_MSIP_OFFSET + hartid * 4UL, 0U);
}
