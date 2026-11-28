/***************************************************************************************
* Entry point for Smmtt test binary
***************************************************************************************/

.option norvc

.section ".text.boot", "ax", @progbits
.globl _start
_start:
    la sp, _stack_top
    la t0, trap_entry
    csrw mtvec, t0

    la t0, _bss_start
    la t1, _bss_end
clear_bss:
    bgeu t0, t1, clear_bss_done
    sd zero, 0(t0)
    addi t0, t0, 8
    j clear_bss
clear_bss_done:

    /*
     * Configure one permissive TOR PMP entry covering [0, 0x88000000):
     * RAM (code/data/MPT tables) and the UART MMIO window. NEMU resets its
     * PMP CSRs to deny-all for S/VS-mode (real-hardware semantics), so a
     * bare-metal test binary that drops into S/VS-mode must program PMP
     * itself or every S/VS access faults with an access exception.
     * L=0 keeps the entry non-locked so M-mode keeps full access.
     * The CSRs are writable in every NEMU configuration, but the check only
     * runs in a build with CONFIG_RV_PMP_CHECK, which Kconfig allows only
     * with CONFIG_PERF_OPT off.
     */
    li t0, 0x0f          # pmpcfg0: R|W|X, A=TOR
    csrw pmpcfg0, t0
    li t0, 0x22000000    # pmpaddr0: TOR top = 0x88000000
    csrw pmpaddr0, t0

    /* a0 = verdict of test_main(): NEMU takes it as the exit status */
    call test_main
    .word 0x0000006b

/*
 * The frame saves every caller-saved integer register and no floating-point
 * state: nothing in the image may execute an FP instruction. The Makefile
 * rejects an image that contains one.
 */
.align 4
trap_entry:
    addi sp, sp, -288
    sd ra, 0(sp)
    sd t0, 8(sp)
    sd t1, 16(sp)
    sd t2, 24(sp)
    sd a0, 32(sp)
    sd a1, 40(sp)
    sd a2, 48(sp)
    sd a3, 56(sp)
    sd a4, 64(sp)
    sd a5, 72(sp)
    sd a6, 80(sp)
    sd a7, 88(sp)
    sd s0, 96(sp)
    sd s1, 104(sp)
    sd s2, 112(sp)
    sd s3, 120(sp)
    sd s4, 128(sp)
    sd s5, 136(sp)
    sd s6, 144(sp)
    sd s7, 152(sp)
    sd s8, 160(sp)
    sd s9, 168(sp)
    sd s10, 176(sp)
    sd s11, 184(sp)
    /* trap_handler is C code: it may clobber every caller-saved register */
    sd t3, 192(sp)
    sd t4, 200(sp)
    sd t5, 208(sp)
    sd t6, 216(sp)

    call trap_handler

    ld ra, 0(sp)
    ld t0, 8(sp)
    ld t1, 16(sp)
    ld t2, 24(sp)
    ld a0, 32(sp)
    ld a1, 40(sp)
    ld a2, 48(sp)
    ld a3, 56(sp)
    ld a4, 64(sp)
    ld a5, 72(sp)
    ld a6, 80(sp)
    ld a7, 88(sp)
    ld s0, 96(sp)
    ld s1, 104(sp)
    ld s2, 112(sp)
    ld s3, 120(sp)
    ld s4, 128(sp)
    ld s5, 136(sp)
    ld s6, 144(sp)
    ld s7, 152(sp)
    ld s8, 160(sp)
    ld s9, 168(sp)
    ld s10, 176(sp)
    ld s11, 184(sp)
    ld t3, 192(sp)
    ld t4, 200(sp)
    ld t5, 208(sp)
    ld t6, 216(sp)
    addi sp, sp, 288
    mret

.section ".bss.stack", "aw", @nobits
.align 12
_stack_bottom:
    .space 131072
_stack_top:
