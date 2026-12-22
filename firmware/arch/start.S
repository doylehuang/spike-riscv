/* RV64 Bare-Metal Multi-Hart Startup & Trap Vector */

    .section .text.init, "ax"
    .globl _start
    .align 2
_start:
    /* Disable machine interrupts during early boot */
    csrw mie, zero
    csrw mip, zero

    /* Read hart ID (also preserve dtb pointer in s1) */
    mv   s1, a1
    csrr s0, mhartid

    /* Limit to 4 harts */
    li   t0, 4
    bgeu s0, t0, _park_hart

    /* Compute per-hart stack pointer: __stack_top - hartid * 16384 */
    la   sp, __stack_top
    slli t1, s0, 14
    sub  sp, sp, t1

    /* Hart 0 clears .bss; secondary harts wait for bss_ready flag */
    bnez s0, _wait_bss

    la   t0, __bss_start
    la   t1, __bss_end
_clear_bss:
    bgeu t0, t1, _bss_done
    sd   zero, 0(t0)
    addi t0, t0, 8
    j    _clear_bss

_bss_done:
    fence rw, rw
    la   t0, _bss_ready_flag
    li   t1, 1
    sw   t1, 0(t0)
    fence rw, rw
    j    _setup_trap

_wait_bss:
    la   t0, _bss_ready_flag
_wait_bss_loop:
    lw   t1, 0(t0)
    beqz t1, _wait_bss_loop
    fence rw, rw

_setup_trap:
    /* Install direct-mode machine trap vector */
    la   t0, trap_vector
    csrw mtvec, t0

    /* Call C entry: hart_main(uint64_t hartid, uint64_t dtb_addr) */
    mv   a0, s0
    mv   a1, s1
    call hart_main

_park_hart:
    wfi
    j    _park_hart

/* Machine-mode Trap Vector: save all GPRs, dispatch to C trap_handler */
    .section .text
    .globl trap_vector
    .align 4
trap_vector:
    addi sp, sp, -256

    sd   ra,    0(sp)
    sd   gp,    8(sp)
    sd   tp,   16(sp)
    sd   t0,   24(sp)
    sd   t1,   32(sp)
    sd   t2,   40(sp)
    sd   s0,   48(sp)
    sd   s1,   56(sp)
    sd   a0,   64(sp)
    sd   a1,   72(sp)
    sd   a2,   80(sp)
    sd   a3,   88(sp)
    sd   a4,   96(sp)
    sd   a5,  104(sp)
    sd   a6,  112(sp)
    sd   a7,  120(sp)
    sd   s2,  128(sp)
    sd   s3,  136(sp)
    sd   s4,  144(sp)
    sd   s5,  152(sp)
    sd   s6,  160(sp)
    sd   s7,  168(sp)
    sd   s8,  176(sp)
    sd   s9,  184(sp)
    sd   s10, 192(sp)
    sd   s11, 200(sp)
    sd   t3,  208(sp)
    sd   t4,  216(sp)
    sd   t5,  224(sp)
    sd   t6,  232(sp)

    csrr a0, mcause
    csrr a1, mepc
    csrr a2, mtval
    mv   a3, sp
    call trap_handler

    /* trap_handler returns updated mepc in a0 */
    csrw mepc, a0

    ld   ra,    0(sp)
    ld   gp,    8(sp)
    ld   tp,   16(sp)
    ld   t0,   24(sp)
    ld   t1,   32(sp)
    ld   t2,   40(sp)
    ld   s0,   48(sp)
    ld   s1,   56(sp)
    ld   a0,   64(sp)
    ld   a1,   72(sp)
    ld   a2,   80(sp)
    ld   a3,   88(sp)
    ld   a4,   96(sp)
    ld   a5,  104(sp)
    ld   a6,  112(sp)
    ld   a7,  120(sp)
    ld   s2,  128(sp)
    ld   s3,  136(sp)
    ld   s4,  144(sp)
    ld   s5,  152(sp)
    ld   s6,  160(sp)
    ld   s7,  168(sp)
    ld   s8,  176(sp)
    ld   s9,  184(sp)
    ld   s10, 192(sp)
    ld   s11, 200(sp)
    ld   t3,  208(sp)
    ld   t4,  216(sp)
    ld   t5,  224(sp)
    ld   t6,  232(sp)

    addi sp, sp, 256
    mret

    .section .data
    .align 4
_bss_ready_flag:
    .word 0
