/* RV64 FreeRTOS Startup: boots Hart 0, parks secondary harts, installs FreeRTOS trap handler */

    .section .text.init, "ax"
    .globl _start
    .align 2
    .extern freertos_risc_v_trap_handler
    .extern main

_start:
    /* Disable machine interrupts during early boot */
    csrw mie, zero
    csrw mip, zero

    /* Only Hart 0 runs single-core FreeRTOS; park any secondary harts */
    csrr t0, mhartid
    bnez t0, _park_hart

    /* Set up boot stack (reused as FreeRTOS ISR stack after scheduler starts) */
    la   sp, __freertos_irq_stack_top

    /* Zero .bss section */
    la   t0, __bss_start
    la   t1, __bss_end
_clear_bss:
    bgeu t0, t1, _bss_done
    sd   zero, 0(t0)
    addi t0, t0, 8
    j    _clear_bss

_bss_done:
    /* Install official FreeRTOS RISC-V direct-mode trap handler */
    la   t0, freertos_risc_v_trap_handler
    csrw mtvec, t0

    /* Jump to FreeRTOS main() */
    call main

_park_hart:
    wfi
    j    _park_hart
