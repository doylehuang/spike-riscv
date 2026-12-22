#include "arch/trap.h"
#include "arch/csr.h"
#include "drivers/clint.h"
#include "drivers/plic.h"
#include "drivers/htif.h"
#include "lib/printf.h"

#define MAX_EXT_IRQS 32

static irq_callback_t g_timer_cb = 0;
static irq_callback_t g_soft_cb  = 0;
static irq_callback_t g_ext_cbs[MAX_EXT_IRQS] = { 0 };

void trap_register_timer_cb(irq_callback_t cb) {
    g_timer_cb = cb;
}

void trap_register_soft_cb(irq_callback_t cb) {
    g_soft_cb = cb;
}

void trap_register_ext_cb(uint32_t irq_id, irq_callback_t cb) {
    if (irq_id < MAX_EXT_IRQS) {
        g_ext_cbs[irq_id] = cb;
    }
}

uint64_t trap_handler(uint64_t mcause, uint64_t mepc, uint64_t mtval, void *frame) {
    (void)frame;
    uint64_t hartid = cpu_hartid();

    if (mcause & MCAUSE_INT_BIT) {
        uint64_t code = mcause & MCAUSE_CODE_MSK;
        switch (code) {
            case IRQ_M_SOFT:
                clint_clear_ipi(hartid);
                if (g_soft_cb) {
                    g_soft_cb(hartid, IRQ_M_SOFT);
                }
                break;

            case IRQ_M_TIMER:
                /* Disable timer by default unless callback re-arms it */
                clint_timer_disable(hartid);
                if (g_timer_cb) {
                    g_timer_cb(hartid, IRQ_M_TIMER);
                }
                break;

            case IRQ_M_EXT: {
                uint32_t irq_id = plic_claim(hartid);
                if (irq_id > 0 && irq_id < MAX_EXT_IRQS && g_ext_cbs[irq_id]) {
                    g_ext_cbs[irq_id](hartid, irq_id);
                }
                if (irq_id > 0) {
                    plic_complete(hartid, irq_id);
                }
                break;
            }

            default:
                kprintf("[Hart %lu] Unhandled interrupt mcause=0x%lx\n", hartid, mcause);
                break;
        }
        return mepc;
    }

    /* Synchronous exception */
    kprintf("\n[FATAL EXCEPTION] Hart=%lu mcause=0x%lx mepc=0x%lx mtval=0x%lx\n",
            hartid, mcause, mepc, mtval);
    htif_exit(99);
}
