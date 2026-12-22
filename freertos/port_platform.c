#include "port_platform.h"

#include "FreeRTOS.h"
#include "task.h"

#include "arch/csr.h"
#include "drivers/plic.h"
#include "drivers/htif.h"
#include "lib/printf.h"

#define MAX_PLIC_IRQS 32U

static freertos_plic_isr_t g_plic_isrs[MAX_PLIC_IRQS] = { 0 };

void freertos_plic_init(void) {
    plic_init_hart(0);
}

void freertos_plic_register_isr(uint32_t irq_id, uint32_t priority, freertos_plic_isr_t handler) {
    if (irq_id > 0 && irq_id < MAX_PLIC_IRQS) {
        g_plic_isrs[irq_id] = handler;
        plic_set_priority(irq_id, priority);
        plic_enable_irq(0, irq_id);
    }
}

/* =========================================================================
 * Official FreeRTOS RISC-V External Interrupt & Exception Callbacks
 * (Called from FreeRTOS-Kernel/portable/GCC/RISC-V/portASM.S)
 * ========================================================================= */
void freertos_risc_v_application_interrupt_handler(uint64_t ulMcause) {
    uint64_t code = ulMcause & MCAUSE_CODE_MSK;

    if (code == IRQ_M_EXT) {
        uint32_t irq_id = plic_claim(0);
        BaseType_t xHigherPriorityTaskWoken = pdFALSE;

        if (irq_id > 0 && irq_id < MAX_PLIC_IRQS && g_plic_isrs[irq_id] != NULL) {
            g_plic_isrs[irq_id](irq_id, &xHigherPriorityTaskWoken);
        }

        if (irq_id > 0) {
            plic_complete(0, irq_id);
        }

        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    } else {
        kprintf("[FreeRTOS] Unhandled async interrupt mcause=0x%lx\n", ulMcause);
    }
}

void freertos_risc_v_application_exception_handler(uint64_t ulMcause) {
    uint64_t mepc  = csr_read(mepc);
    uint64_t mtval = csr_read(mtval);
    kprintf("\n[FreeRTOS FATAL EXCEPTION] mcause=0x%lx mepc=0x%lx mtval=0x%lx\n",
            ulMcause, mepc, mtval);
    htif_exit(99);
}

/* =========================================================================
 * FreeRTOS Kernel Hooks
 * ========================================================================= */
void vApplicationIdleHook(void) {
    /* Let Spike advance mtime efficiently until next tick or PLIC interrupt */
    cpu_wfi();
}

void vApplicationMallocFailedHook(void) {
    kprintf("\n[FreeRTOS FATAL] pvPortMalloc() failed!\n");
    htif_exit(97);
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName) {
    (void)xTask;
    kprintf("\n[FreeRTOS FATAL] Stack overflow in task: %s\n",
            pcTaskName ? pcTaskName : "(unknown)");
    htif_exit(98);
}

void freertos_assert_failed(const char *file, int line) {
    kprintf("\n[FreeRTOS ASSERT FAILED] %s:%d\n", file, line);
    htif_exit(96);
}
