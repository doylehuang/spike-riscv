#ifndef LIB_SPINLOCK_H
#define LIB_SPINLOCK_H

#include <stdint.h>

typedef struct {
    volatile uint32_t lock;
} spinlock_t;

#define SPINLOCK_INIT { 0 }

static inline void spin_lock(spinlock_t *l) {
    uint32_t prev;
    do {
        __asm__ volatile(
            "amoswap.w.aq %0, %2, (%1)"
            : "=r"(prev)
            : "r"(&l->lock), "r"(1U)
            : "memory"
        );
    } while (prev != 0);
}

static inline void spin_unlock(spinlock_t *l) {
    __asm__ volatile(
        "amoswap.w.rl zero, zero, (%0)"
        :
        : "r"(&l->lock)
        : "memory"
    );
}

#endif /* LIB_SPINLOCK_H */
