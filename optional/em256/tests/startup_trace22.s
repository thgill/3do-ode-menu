.syntax unified
.arm
.text
.global marker, record, context, terminal_hold
.macro PTR reg, target
    ldr \reg, 99f
98: add \reg, pc, \reg
    b 97f
99: .word \target - 98b - 8
97:
.endm
marker:
.Lbase:
    push {lr}
    bl .Lbase - 0xd744 + 0xac8
    push {r0-r2, lr}
    mrs r2, cpsr
    cmp r0, #0
    blt .Lmath_failed21
    msr cpsr_f, r2
    pop {r0-r2, lr}
    pop {lr}
    mov pc, lr
.Lmath_failed21:
    PTR r1, .Lvalues
    str r0, [r1]
    str r2, [r1, #4]
    mov r0, #0x34
    str r0, [r1, #12]
    and r0, r2, #0x1f
    cmp r0, #0x10
    bne .Lsuper
    PTR r0, .Lsuper
    swi 0x1001d
    b .
.Lsuper:
    mrs r0, cpsr
    orr r0, r0, #0xc0
    msr cpsr_c, r0
    mov r0, #0x34
    bl .Lrender
    mov r0, #0x03400000
    mov r1, #11
terminal_hold:
    str r1, [r0, #0x2c]
    b terminal_hold
.Lrender:
    push {r4-r11, lr}
    mov r0, #0x2c0000
    mov r1, #0
    mov r2, #38400
    mov r3, #0x03400000
    mov r4, #11
1:  str r4, [r3, #0x2c]
    str r1, [r0], #4
    subs r2, r2, #1
    bne 1b
    PTR r0, .Ltitle
    mov r1, #8
    mov r2, #12
    bl .Ltext
    PTR r0, .Lstop
    mov r1, #8
    mov r2, #36
    bl .Ltext
    PTR r0, .Lvalues
    ldr r0, [r0]
    mov r1, #8
    mov r2, #60
    mov r3, #8
    bl .Lhex
    ldr r0, .Lmctl
    ldr r1, [r0]
    orr r1, r1, #0x6000
    str r1, [r0]
    pop {r4-r11, pc}
.Lmctl: .word 0x03300008
.include "tests/diag_draw14.inc"
.Lfont: .incbin "tests/startup_font22.bin"
.Ltitle: .asciz "EM256 TEST22 STARTUP"
.Lstop: .asciz "STAGE 34 MATH RETURNED"
.balign 4
record:
.Lvalues: .space 16
context:
.Lcontext: .space 24

.include "tests/pio21.inc"
