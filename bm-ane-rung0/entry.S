/* BMN rung-0 entry: the Aura stage-2 path vectors to the payload image base
 * + 0x800 (the raw-image convention, chainload.h CHAINLOAD_ENTRY_OFFSET) with
 * x0 = pointer to the prepared FDT, entered at EL2 with the MMU and caches
 * off and interrupts masked. x19 keeps the FDT pointer across the C call.
 */
    .section .text.boot, "ax"
    .space 0x800
    .global _start
_start:
    mov x19, x0
    bl bmn_main
    /* Halt visibly: park in WFI, never return to the loader. */
1:  wfi
    b 1b
