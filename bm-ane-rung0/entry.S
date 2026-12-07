/* BMN rung-0 entry: the Aura stage-2 path vectors to the payload image base
 * + 0x800 (the raw-image convention, chainload.h CHAINLOAD_ENTRY_OFFSET) with
 * x0 = pointer to the prepared FDT, entered at EL2 with the MMU and caches
 * off and interrupts masked. x19 keeps the FDT pointer across the C call.
 * SP is not part of that contract (the vector path happens to be a C call on
 * the loader's stack today, but nothing documents it), so the payload
 * installs its own 16 KiB stack before touching C.
 */
    .section .text.boot, "ax"
    .space 0x800
    .global _start
_start:
    mov x19, x0
    adrp x9, bmn_stack_top
    add  x9, x9, :lo12:bmn_stack_top
    mov  sp, x9
    bl bmn_main
    /* Halt visibly: park in WFI, never return to the loader. */
1:  wfi
    b 1b

    /* Private C stack. PROGBITS so objcopy -O binary carries it inside the
     * flat image (a NOBITS section lands outside the loaded bytes). */
    .section .stack, "aw", %progbits
    .align 4
bmn_stack:
    .space 0x4000
bmn_stack_top:
