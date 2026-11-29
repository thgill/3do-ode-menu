@ Bounded history: global256bytes + four2304byte records in additional BSS.
.global open_trace, lookup_open_return, cache_mode_trace, raw_io_trace
.global read_before, read_after, read_pointer, history_pointer, lookup_record
.macro SAVE_TRACE
    push {r0-r12, lr}
    mrs r0, cpsr
    push {r0}
.endm
.macro RESTORE_TRACE
    pop {r0}
    msr cpsr_f, r0
    pop {r0-r12, lr}
.endm
open_trace:
    SAVE_TRACE
    PTR r4, lookup_record
    mov r0, #0
    mov r1, #384
    mov r2, r4
1:  str r0, [r2], #4
    subs r1, r1, #4
    bne 1b
    bl history_pointer
    mov r1, #0
    str r1, [r0] @ total attempts; old slots ignored when count0
    add r0, r0, #0x20
    mov r2, #0xe0
1:  str r1, [r0], #4
    subs r2, r2, #4
    bne 1b
    bl .Llookup_task
    str r0, [r4, #4]
    mov r0, #1
    str r0, [r4, #8]
    RESTORE_TRACE
    swi 0x30000
lookup_open_return:
    SAVE_TRACE
    PTR r4, lookup_record
    ldr r0, [sp, #4]
    str r0, [r4, #60]
    mov r0, #0
    str r0, [r4, #8]
    RESTORE_TRACE
    b .Lbase - 0x8768 + 0x77a0
cache_mode_trace:
    SAVE_TRACE
    bl .Ltarget_task
    cmp r0, #1
    bne 1f
    PTR r4, lookup_record
    ldr r0, [sp, #4]
    cmp r0, #0
    ldrne r1, [r4, #324]
    addne r1, r1, #1
    strne r1, [r4, #324]
    mov r0, #0
    str r0, [sp, #4]
1:  RESTORE_TRACE
    str r0, [sp, #0x54]
    b .Lbase - 0x8768 + 0x3db0
.Llookup_task:
    PTR r0, .Lbase
    ldr r1, .Lread_fs_offset
    sub r0, r0, r1
    ldr r0, [r0, #0x6f4]
    ldr r0, [r0]
    ldr r0, [r0, #0x98]
    mov pc, lr
.Ltarget_task:
    push {r4, lr}
    PTR r4, lookup_record
    ldr r0, [r4, #8]
    cmp r0, #1
    bne 1f
    bl .Llookup_task
    ldr r1, [r4, #4]
    cmp r0, r1
    moveq r0, #1
    movne r0, #0
1:  pop {r4, pc}
history_pointer:
    PTR r0, .Lbase
    ldr r1, .Lread_fs_offset
    sub r0, r0, r1
    ldr r1, [r0, #0x14]
    ldr r2, [r0, #0x18]
    add r0, r0, r1
    add r0, r0, r2
    add r0, r0, #0x700
    add r0, r0, #0x88
    mov pc, lr
@ Return current ring slot, or zero if no attempt.
read_pointer:
    push {lr}
    bl history_pointer
    ldr r1, [r0]
    cmp r1, #0
    moveq r0, #0
    popeq {pc}
    sub r1, r1, #1
    and r1, r1, #3
    add r1, r1, r1, lsl #3
    add r0, r0, r1, lsl #8
    add r0, r0, #256
    pop {pc}
.Lread_fs_offset: .word 0x8768
.Lobject_valid:
    cmp r0, #0x1000
    movlo pc, lr
    ldr r1, .Lobject_limit
    cmp r0, r1
    movhi pc, lr
    tst r0, #3
    mov pc, lr
.Lobject_limit: .word 0x002fff00
.Lread_buffer_valid:
    cmp r0, #0x1000
    movlo pc, lr
    ldr r1, .Lread_buffer_limit
    cmp r0, r1
    movhi pc, lr
    tst r0, #3
    mov pc, lr
.Lread_buffer_limit: .word 0x002ff800

read_before:
    SAVE_TRACE
    bl .Ltarget_task
    cmp r0, #1
    bne .Lbefore_done
    bl history_pointer
    ldr r1, [r0]
    add r1, r1, #1
    str r1, [r0]
    bl read_pointer
    mov r7, r0
    mov r1, #0
    mov r2, #0x900
1:  str r1, [r0], #4
    subs r2, r2, #4
    bne 1b
    bl history_pointer
    ldr r1, [r0]
    str r1, [r7, #76] @ absolute sequence
    mov r0, #1
    str r0, [r7]
    ldr r4, [sp, #20]
    str r4, [r7, #80]
    ldr r6, [sp, #28]
    str r6, [r7, #8]
    mov r0, r4
    bl .Lobject_valid
    bne .Lbefore_request
    ldr r5, [r4, #0x74]
    str r5, [r7, #12]
    mov r0, r5
    bl .Lobject_valid
    bne .Lbefore_request
    ldr r0, [r5, #0x84]
    str r0, [r7, #64]
    ldr r0, [r5, #0x6c]
    str r0, [r7, #68]
    ldr r0, [r5, #0x64]
    str r0, [r7, #72]
    ldr r0, [r5, #0x5c]
    str r0, [r7, #84]
    add r0, r5, #0x24
    add r1, r7, #0x800
    add r1, r1, #0xa0
    mov r2, #32
1:  ldrb r3, [r0], #1
    strb r3, [r1], #1
    subs r2, r2, #1
    bne 1b
.Lbefore_request:
    mov r0, r6
    bl .Lobject_valid
    bne .Lbefore_done
    ldr r0, [r6, #0x40]
    str r0, [r7, #16]
    ldr r0, [r6, #0x50]
    str r0, [r7, #20]
    ldr r0, [r6, #0x4c]
    str r0, [r7, #24]
    ldr r1, [r7, #20]
    cmp r1, #2048
    bne .Lbefore_done
    bl .Lread_buffer_valid
    bne .Lbefore_done
    ldm r0, {r1-r6, r8-r9}
    add r0, r7, #96
    stm r0, {r1-r6, r8-r9}
    mov r0, #1
    str r0, [r7, #4]
.Lbefore_done:
    RESTORE_TRACE
    mov r0, r6
    b .Lbase - 0x8768 + 0x4590

read_after:
    SAVE_TRACE
    bl .Ltarget_task
    cmp r0, #1
    bne .Lafter_done
    bl read_pointer
    cmp r0, #0
    beq .Lafter_done
    mov r7, r0
    ldr r0, [r7]
    cmp r0, #1
    bne .Lafter_done
    ldr r6, [sp, #28]
    ldr r0, [r7, #8]
    cmp r0, r6
    bne .Lafter_done
    mov r0, #2
    str r0, [r7]
    ldr r0, [sp, #4]
    str r0, [r7, #32]
    ldr r0, [sp]
    str r0, [r7, #88]
    mov r0, r6
    bl .Lobject_valid
    bne .Lafter_done
    ldr r0, [r6, #0x5c]
    str r0, [r7, #36]
    ldr r0, [r6, #0x54]
    str r0, [r7, #40]
    ldr r0, [r6, #0x4c]
    str r0, [r7, #28]
    ldr r1, [r7, #24]
    cmp r0, r1
    bne .Lafter_done
    ldr r1, [r6, #0x50]
    cmp r1, #2048
    bne .Lafter_done
    bl .Lread_buffer_valid
    bne .Lafter_done
    ldr r1, [r7, #4]
    orr r1, r1, #6
    str r1, [r7, #4]
    mov r5, r0
    add r1, r7, #0x800
    add r1, r1, #0xc0
    add r0, r5, #12
    mov r2, #8
1:  ldrb r3, [r0], #1
    strb r3, [r1], #1
    subs r2, r2, #1
    bne 1b
    add r6, r7, #128
    mov r12, #128
1:  ldm r5!, {r0-r3}
    stm r6!, {r0-r3}
    subs r12, r12, #1
    bne 1b
.Lafter_done:
    RESTORE_TRACE
    cmp r0, #0
    b .Lbase - 0x8768 + 0x4598

raw_io_trace:
    SAVE_TRACE
    bl .Ltarget_task
    cmp r0, #1
    bne .Lraw_done
    PTR r4, lookup_record
    ldr r0, [r4, #328]
    add r0, r0, #1
    str r0, [r4, #328]
    bl read_pointer
    cmp r0, #0
    beq .Lraw_done
    mov r7, r0
    ldr r0, [r7]
    cmp r0, #2
    bne .Lraw_done
    mov r0, #3
    str r0, [r7]
    ldr r0, [sp, #4]
    str r0, [r7, #44]
    ldr r0, [r7, #4]
    tst r0, #2
    beq .Lraw_done
    ldr r5, [r7, #28]
    mov r0, r5
    bl .Lread_buffer_valid
    bne .Lraw_done
    ldrb r0, [r5, #15]
    add r1, r7, #0x800
    strb r0, [r1, #0xc8]
    ldrb r0, [r5, #19]
    strb r0, [r1, #0xc9]
    ldm r5, {r0-r3, r8-r11}
    add r6, r7, #0x880
    stm r6, {r0-r3, r8-r11}
    add r5, r7, #128
    mov r0, #0
    mov r1, #32
1:  ldrb r2, [r5], #1
    ldrb r3, [r6], #1
    cmp r2, r3
    addne r0, r0, #1
    subs r1, r1, #1
    bne 1b
    str r0, [r7, #48]
    cmp r0, #0
    ldreq r0, [r7, #4]
    orreq r0, r0, #8
    streq r0, [r7, #4]
.Lraw_done:
    RESTORE_TRACE
    teq r0, #0
    b .Lbase - 0x8768 + 0x3e34

@ Terminal only: checksums from preserved copies; original reads already returned.
.Lhistory_crc:
    push {r4-r11, lr}
    bl history_pointer
    mov r4, r0
    ldr r10, [r4]
    cmp r10, #4
    movhi r10, #4
    add r4, r4, #256
.Lcrc_record:
    cmp r10, #0
    beq .Lcrc_done
    ldr r0, [r4, #4]
    tst r0, #2
    beq .Lcrc_next
    add r5, r4, #128
    mvn r6, #0
    ldr r8, .Lread_poly
    mov r9, #2048
1:  mov r0, #0x03400000
    mov r1, #11
    str r1, [r0, #0x2c]
    ldrb r0, [r5], #1
    eor r6, r6, r0
    mov r2, #8
2:  movs r6, r6, lsr #1
    eorcs r6, r6, r8
    subs r2, r2, #1
    bne 2b
    subs r9, r9, #1
    bne 1b
    mvn r6, r6
    str r6, [r4, #52]
    ldr r0, [r4, #4]
    orr r0, r0, #16
    str r0, [r4, #4]
.Lcrc_next:
    add r4, r4, #0x900
    sub r10, r10, #1
    b .Lcrc_record
.Lcrc_done:
    pop {r4-r11, pc}
.Lread_poly: .word 0xedb88320
.balign 4
lookup_record: .space 384
