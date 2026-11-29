@ Preserve the LoadCode caller on its own stack. All diagnostic state, MMIO
@ and filesystem restoration writes run in a returning privileged callback.
@ CallBackSuper (kernel SWI29) receives code,r1,r2,r3 and invokes code(r1,r2,r3).
.global success_gate22, success_worker22
.macro BACKPTR22 reg, target
1:  sub \reg, pc, #((1b + 8 - \target) & 0xff00)
    sub \reg, \reg, #((1b + 8 - \target) & 0xff)
.endm
success_gate22:
    SAVE_TRACE
    mov r1, sp
    mrs r0, cpsr
    and r0, r0, #0x1f
    cmp r0, #0x10
    bne .Ldirect22
    adr r0, success_worker22
    swi 0x1001d
    b .Lreturned22
.Ldirect22:
    mov r0, r1
    bl success_worker22
.Lreturned22:
    cmp r0, #0
    bge .Lstatus22
    @ A denied callback must use normal LoadCode failure cleanup. In particular,
    @ do not retry a privileged display or touch hardware from user mode.
    str r0, [sp, #24] @ r5 is the original LoadCode operation's error result.
    RESTORE_TRACE
    b .Lbase - 0x8768 + 0x7ab4
.Lstatus22:
    cmp r0, #1
    bne .Lreject22
    RESTORE_TRACE
    cmp r8, r6
    b .Lbase - 0x8768 + 0x7a94
.Lreject22:
    RESTORE_TRACE
    b terminal_marker

success_worker22:
    push {r4-r11, lr}
    mov r11, r0 @ explicit saved caller frame; supervisor SP is a different bank
    bl history_pointer
    mov r10, r0
    ldr r0, [r10, #0x18]
    cmp r0, #1
    beq .Laccepted22
    BACKPTR22 r1, .Lrecord
    mov r0, #0xe1
    str r0, [r1]
    ldr r0, [r11, #20] @ original r4: complete allocated file image
    str r0, [r1, #8]
    ldr r0, [r11, #36] @ original r8: complete file length
    str r0, [r1, #12]
    bl .Lcompare
    BACKPTR22 r1, .Lrecord
    ldr r0, [r1, #60]
    cmp r0, #1
    bne .Linvalid22
    ldr r0, [r1, #36]
    ldr r2, .Lmath_crc22
    cmp r0, r2
    bne .Linvalid22
    ldr r0, [r1, #40]
    cmp r0, #0
    bne .Linvalid22
    mov r0, #1
    str r0, [r10, #0x18]
    BACKPTR22 r4, .Lbase
    ldr r0, .Lread_fs_offset
    sub r4, r4, r0
    adr r5, .Lrestore_fs22
    mov r6, #17
.Lrestore_next22:
    ldm r5!, {r0, r1}
    str r1, [r4, r0]
    subs r6, r6, #1
    bne .Lrestore_next22
.Laccepted22:
    mov r0, #1
    pop {r4-r11, pc}
.Linvalid22:
    mov r0, #0
    pop {r4-r11, pc}
.Lmath_crc22: .word 0x59418ddb
.Lrestore_fs22:
    .word 0x3dac, 0xe58d0054
    .word 0x779c, 0xef030000
    .word 0x458c, 0xe1a00006
    .word 0x4594, 0xe3500000
    .word 0x3e30, 0xe3300000
    .word 0x787c, 0xe1b05000
    .word 0x7880, 0x4a00008b
    .word 0x7800, 0x3a0000b4
    .word 0x78a4, 0x3a000081
    .word 0x78b8, 0x1a00007c
    .word 0x78d4, 0xba000075
    .word 0x7a8c, 0x1a000008
    .word 0x77a8, 0xba00011b
    .word 0x77d0, 0xba0000c4
    .word 0x7848, 0x0a0000a3
    .word 0x7978, 0x0a00004d
    .word 0x7a90, 0xe1580006
