#ifndef DRIVERS_CLINT_H
#define DRIVERS_CLINT_H

#include <stdint.h>

/* CLINT: Machine Timer & Software Interrupt (IPI) Driver */
uint64_t clint_get_mtime(void);
void     clint_set_mtimecmp(uint64_t hartid, uint64_t cmp);
void     clint_timer_set_delta(uint64_t hartid, uint64_t ticks);
void     clint_timer_disable(uint64_t hartid);

void     clint_send_ipi(uint64_t target_hartid);
void     clint_clear_ipi(uint64_t hartid);

#endif /* DRIVERS_CLINT_H */
