#ifndef ARCH_CSR_H
#define ARCH_CSR_H

#include <stdint.h>

#define csr_read(csr) ({                          \
    uint64_t __v;                                 \
    __asm__ volatile("csrr %0, " #csr : "=r"(__v)); \
    __v;                                          \
})

#define csr_write(csr, val) ({                    \
    uint64_t __v = (uint64_t)(val);               \
    __asm__ volatile("csrw " #csr ", %0" :: "r"(__v)); \
})

#define csr_set(csr, val) ({                      \
    uint64_t __v = (uint64_t)(val);               \
    __asm__ volatile("csrs " #csr ", %0" :: "r"(__v)); \
})

#define csr_clear(csr, val) ({                    \
    uint64_t __v = (uint64_t)(val);               \
    __asm__ volatile("csrc " #csr ", %0" :: "r"(__v)); \
})

/* mstatus bits */
#define MSTATUS_MIE  (1ULL << 3)
#define MSTATUS_MPIE (1ULL << 7)

/* mie / mip bits */
#define MIP_MSIP     (1ULL << 3)   /* Machine software interrupt */
#define MIP_MTIP     (1ULL << 7)   /* Machine timer interrupt    */
#define MIP_MEIP     (1ULL << 11)  /* Machine external interrupt */

#define MIE_MSIE     MIP_MSIP
#define MIE_MTIE     MIP_MTIP
#define MIE_MEIE     MIP_MEIP

/* mcause fields */
#define MCAUSE_INT_BIT  (1ULL << 63)
#define MCAUSE_CODE_MSK (~MCAUSE_INT_BIT)

#define IRQ_M_SOFT   3
#define IRQ_M_TIMER  7
#define IRQ_M_EXT    11

static inline void cpu_enable_irq(void) {
    csr_set(mstatus, MSTATUS_MIE);
}

static inline void cpu_disable_irq(void) {
    csr_clear(mstatus, MSTATUS_MIE);
}

static inline void cpu_wfi(void) {
    __asm__ volatile("wfi");
}

static inline uint64_t cpu_hartid(void) {
    return csr_read(mhartid);
}

static inline void mb(void) {
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

#endif /* ARCH_CSR_H */
