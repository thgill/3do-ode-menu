.global file_read_trace, file_late_trace
@ Global BSS+20 flags,24 IO result,28 actual,2C buffer,30 requested,
@ 34 compared F3 word,38 IOReq,3C copy-control flags,40 early48,70 late48,A0 control32.
file_read_trace:
    SAVE_TRACE
    bl history_pointer
    mov r7, r0
    ldr r0, [sp, #4]
    str r0, [r7, #0x24]
    ldr r5, [sp, #40] @ original r9 buffer
    str r5, [r7, #0x2c]
    ldr r0, [sp, #0x184] @ original sp+148 requested count
    str r0, [r7, #0x30]
    ldr r6, [sp, #0x1ac] @ original sp+170 IOReq
    str r6, [r7, #0x38]
    mov r0, r6
    bl .Lobject_valid
    bne .Lfile_early_done
    ldr r0, [r6, #0x54]
    str r0, [r7, #0x28]
    cmp r0, #48
    blo .Lfile_early_done
    mov r0, r5
    bl .Lfile_buffer_valid
    bne .Lfile_early_done
    add r6, r7, #0x40
    mov r2, #48
1:  ldrb r0, [r5], #1
    strb r0, [r6], #1
    subs r2, r2, #1
    bne 1b
    ldr r0, [r7, #0x20]
    orr r0, r0, #1
    str r0, [r7, #0x20]
.Lfile_early_done:
    RESTORE_TRACE
    movs r5, r0
    b .Lbase - 0x8768 + 0x7880
.Lfile_buffer_valid:
    cmp r0, #0x1000
    movlo pc, lr
    ldr r1, .Lfile_buffer_limit
    cmp r0, r1
    movhi pc, lr
    tst r0, #3
    mov pc, lr
.Lfile_buffer_limit: .word 0x002fffd0
file_late_trace:
    push {r4-r7, lr}
    bl history_pointer
    mov r7, r0
    PTR r4, .Lrecord
    ldr r0, [r4, #24]
    cmp r0, #48
    blo .Lfile_late_done
    ldr r5, [r4, #8]
    mov r0, r5
    bl .Lfile_buffer_valid
    bne .Lfile_late_done
    add r6, r7, #0x70
    mov r2, #48
1:  ldrb r0, [r5], #1
    strb r0, [r6], #1
    subs r2, r2, #1
    bne 1b
    ldr r0, [r7, #0x20]
    orr r0, r0, #2
    str r0, [r7, #0x20]
.Lfile_late_done:
    pop {r4-r7, pc}
.Lcopy_control:
    push {r4-r7, lr}
    bl history_pointer
    mov r7, r0
    PTR r5, .Lexpected_header
    add r6, r7, #0xa0
    ldm r5!, {r0-r3}
    stm r6!, {r0-r3}
    ldm r5!, {r0-r3}
    stm r6!, {r0-r3}
    mov r4, #0
    sub r5, r5, #32
    ldrb r0, [r5, #15]
    cmp r0, #0x3b
    bne 1f
    ldrb r0, [r5, #19]
    cmp r0, #0x11
    orreq r4, r4, #1
1:  sub r6, r6, #32
    mov r2, #32
2:  ldrb r0, [r5], #1
    ldrb r1, [r6], #1
    cmp r0, r1
    bne 3f
    subs r2, r2, #1
    bne 2b
    orr r4, r4, #2
3:  str r4, [r7, #0x3c]
    pop {r4-r7, pc}
