/* common/nrf52840/startup_nrf52840.c — reset handler and vector table.
 *
 * Copies .data from flash, clears .bss, runs constructors, calls main().
 * All faults go to one handler that prints the fault status and the
 * stacked PC on the UART (hal_fault in hal-nrf52840.c) and then halts.
 * Peripheral interrupts are not used, so their vectors are left at 0.
 */
#include <stdint.h>

extern uint32_t __etext, __data_start__, __data_end__, __bss_start__, __bss_end__;
extern uint32_t __stack_top;
extern void __libc_init_array(void);
extern int main(void);
extern void hal_fault(uint32_t *frame, uint32_t exc_return);

void Reset_Handler(void);
void Fault_Handler(void);

/* -nostartfiles drops crti/crtn: __libc_init_array still calls _init */
void _init(void) { }
void _fini(void) { }

__attribute__((naked)) void Fault_Handler(void)
{
    __asm__ volatile (
        "tst   lr, #4        \n"
        "ite   eq            \n"
        "mrseq r0, msp       \n"
        "mrsne r0, psp       \n"
        "mov   r1, lr        \n"
        "b     hal_fault     \n");
}

void Reset_Handler(void)
{
    uint32_t *src = &__etext, *dst = &__data_start__;
    while (dst < &__data_end__) *dst++ = *src++;
    for (dst = &__bss_start__; dst < &__bss_end__; ) *dst++ = 0;
    __libc_init_array();
    main();
    for (;;) { }
}

/* ARMv7-M: SP, Reset, NMI, HardFault, MemManage, BusFault, UsageFault,
 * 4 reserved, SVCall, DebugMon, reserved, PendSV, SysTick, then 48 IRQs. */
__attribute__((section(".isr_vector"), used))
const void *const vector_table[16 + 48] = {
    &__stack_top,
    (const void *)Reset_Handler,
    (const void *)Fault_Handler,   /* NMI */
    (const void *)Fault_Handler,   /* HardFault */
    (const void *)Fault_Handler,   /* MemManage */
    (const void *)Fault_Handler,   /* BusFault */
    (const void *)Fault_Handler,   /* UsageFault */
};
