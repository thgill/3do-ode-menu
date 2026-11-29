.Ltext:
    push {r4-r7, lr}
    mov r4, r0
    mov r5, r1
    mov r6, r2
1:  ldrb r0, [r4], #1
    cmp r0, #0
    beq 2f
    mov r1, r5
    mov r2, r6
    bl .Lglyph
    add r5, r5, #6
    b 1b
2:  pop {r4-r7, pc}
.Lhex:
    push {r4-r8, lr}
    mov r4, r0
    mov r5, r1
    mov r6, r2
    sub r7, r3, #1
    mov r7, r7, lsl #2
1:  mov r0, r4, lsr r7
    and r0, r0, #15
    cmp r0, #10
    addlo r0, r0, #'0'
    addhs r0, r0, #('A'-10)
    mov r1, r5
    mov r2, r6
    bl .Lglyph
    add r5, r5, #6
    subs r7, r7, #4
    bpl 1b
    pop {r4-r8, pc}
.Lglyph:
    push {r4-r9, lr}
    sub r0, r0, #32
    cmp r0, #59
    bhs .Lglyphdone
    add r0, r0, r0, lsl #2
    PTR r6, .Lfont
    add r6, r6, r0
    mov r4, r1
    mov r5, r2
    mov r7, #0
.Lcol:
    ldrb r8, [r6], #1
    mov r9, #0
.Lbit:
    mov r0, #0x03400000
    mov r1, #11
    str r1, [r0, #0x2c]
    tst r8, #1
    beq .Lblank
    add r2, r5, r9          @ actual scanline, no halfword instructions
    mov r0, r2, lsr #1
    add r0, r0, r0, lsl #2
    mov r0, r0, lsl #8
    add r1, r4, r7
    add r0, r0, r1, lsl #2
    add r0, r0, #0x2c0000
    ldr r1, [r0]
    ldr r3, .Lwhite
    tst r2, #1
    orreq r1, r1, r3, lsl #16
    orrne r1, r1, r3
    str r1, [r0]
.Lblank:
    mov r8, r8, lsr #1
    add r9, r9, #1
    cmp r9, #7
    blo .Lbit
    add r7, r7, #1
    cmp r7, #5
    blo .Lcol
.Lglyphdone:
    pop {r4-r9, pc}
.Lwhite: .word 0x00007fff
