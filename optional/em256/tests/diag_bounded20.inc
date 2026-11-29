@ Bounded upper-case RAM string: r0 pointer, r1 x, r2 y, r3 max characters.
.Lbounded_text:
    push {r4-r7, lr}
    mov r4, r0
    mov r5, r1
    mov r6, r2
    mov r7, r3
1:  cmp r7, #0
    beq 3f
    cmp r4, #0x1000
    blo 3f
    ldr r0, .Lname_limit
    cmp r4, r0
    bhi 3f
    ldrb r0, [r4], #1
    cmp r0, #0
    beq 3f
    cmp r0, #'a'
    blo 2f
    cmp r0, #'z'
    subls r0, r0, #32
2:  mov r1, r5
    mov r2, r6
    bl .Lglyph
    add r5, r5, #6
    sub r7, r7, #1
    b 1b
3:  pop {r4-r7, pc}
.Lname_limit: .word 0x002fffff
