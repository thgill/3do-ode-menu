@ Terminal only: compare captured first32 bytes, report overlap, no source writes.
.global history_analyze20
history_analyze20:
    push {r4-r11, lr}
    bl history_pointer
    mov r11, r0
    ldr r10, [r11]
    cmp r10, #4
    movhi r10, #4
    add r4, r11, #256
    add r11, r11, #0x2500
.Lanalysis20_loop:
    cmp r10, #0
    beq .Lanalysis20_done
    add r8, r4, #0x800
    add r8, r8, #0xd0
    mov r0, #0
    mov r1, r8
    mov r2, #8
1:  str r0, [r1], #4
    subs r2, r2, #1
    bne 1b
    mvn r0, #1
    str r0, [r8, #8] @ FE: not compared
    ldr r0, [r4, #64]
    ldr r1, [r4, #16]
    adds r0, r0, r1
    mvncs r0, #0
    str r0, [r8, #28]
    mov r7, #0
    PTR r5, .Lbase
    ldr r0, [r4, #24]
    mov r1, r5
    mov r2, r11
    bl .Loverlap20
    cmp r0, #0
    orrne r7, r7, #1
    ldr r0, [r4, #28]
    mov r1, r5
    mov r2, r11
    bl .Loverlap20
    cmp r0, #0
    orrne r7, r7, #2
    ldr r0, [r4, #24]
    mov r1, #0x2c0000
    ldr r2, .Lframe_end20
    bl .Loverlap20
    cmp r0, #0
    orrne r7, r7, #4
    ldr r0, [r4, #28]
    mov r1, #0x2c0000
    ldr r2, .Lframe_end20
    bl .Loverlap20
    cmp r0, #0
    orrne r7, r7, #8
    str r7, [r8, #24]
.Lanalysis20_next:
    add r4, r4, #0x900
    sub r10, r10, #1
    b .Lanalysis20_loop
.Lanalysis20_done:
    pop {r4-r11, pc}
@ r0 bufferstart,r1 regionstart,r2 exclusiveend. 2048-byte potential copy.
.Loverlap20:
    adds r3, r0, #2048
    movcs r0, #0
    movcs pc, lr
    cmp r0, r2
    movhs r0, #0
    movhs pc, lr
    cmp r3, r1
    movls r0, #0
    movhi r0, #1
    mov pc, lr
.Lframe_end20: .word 0x002e5800
.balign 4
