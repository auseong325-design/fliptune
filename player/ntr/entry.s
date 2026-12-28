// DS-only entry. TWiLight Menu++ checks the ARM9 entry instructions
// before the unit code. The generic BlocksDS entry advertises TWL SD
// support even when ndstool omitted both TWL binaries. With a dedicated
// entry and ARM7 in IWRAM, the menu starts the DS loader and supplies
// fat:/. Leave CPU synchronisation and memory setup to the SDK.
    .syntax unified
    .section .crt0, "ax", %progbits
    .arm
    .balign 4
    .global ntr_entry
    .type ntr_entry, %function
ntr_entry:
    mov r0, #0x04000000
    mov r1, #0
    str r1, [r0, #0x208]    // REG_IME = 0 before either CPU installs IRQs
    b _start
    .size ntr_entry, . - ntr_entry
