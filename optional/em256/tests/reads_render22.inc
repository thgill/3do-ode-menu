.Lrender:
    push {r4-r11, lr}
    bl .Lhistory_crc
    bl history_analyze20
    mov r0, #0x2c0000
    mov r1, #0
    mov r2, #38400
    mov r3, #0x03400000
    mov r4, #11
1:  str r4, [r3, #0x2c]
    str r1, [r0], #4
    subs r2, r2, #1
    bne 1b
    mov r11, #8
    PTR r0, .Lr20str0
    mov r1, #8
    mov r2, r11
    bl .Ltext
    add r11, r11, #8
    PTR r10, .Lrecord
    ldr r0, [r10, #0]
    mov r1, #8
    mov r2, r11
    mov r3, #2
    bl .Lhex
    ldr r0, [r10]
    cmp r0, #0xe1
    moveq r0, #'M'
    movne r0, #'R'
    mov r1, #26
    mov r2, r11
    bl .Lglyph
    ldr r0, [r10]
    cmp r0, #0xe1
    ldreq r0, [r10, #36]
    ldrne r0, [r10, #28]
    mov r1, #32
    mov r2, r11
    mov r3, #8
    bl .Lhex
    bl history_pointer
    mov r8, r0
    mov r6, r0
    PTR r7, lookup_record
    bl .Ldraw_top20
    ldr r9, [r8]
    mov r10, #0
    cmp r9, #4
    subhi r10, r9, #4
    movhi r9, #4
.Lrows20:
    cmp r9, #0
    beq .Lfile20
    and r0, r10, #3
    add r0, r0, r0, lsl #3
    add r7, r8, r0, lsl #8
    add r7, r7, #256
    add r6, r7, #0x800
    add r6, r6, #0xd0
    bl .Ldraw_read20
    add r10, r10, #1
    sub r9, r9, #1
    b .Lrows20
.Lfile20:
    mov r11, #216
    mov r7, r8
    bl .Ldraw_file20
    pop {r4-r11, pc}
.balign 4
@ Table-driven terminal rows. Each field: spec16/column8/width8.
.Ldraw_top20:
    push {r4-r5, r9-r10, lr}
    PTR r5, .Ltop_table20
    b .Ldraw_row20
.Ldraw_file20:
    push {r4-r5, r9-r10, lr}
    PTR r5, .Lfile_table20
    b .Ldraw_row20
.Ldraw_read20:
    push {r4-r5, r9-r10, lr}
    PTR r5, .Lread_table20
.Ldraw_row20:
    ldr r9, [r5]
    cmp r9, #0
    beq .Ldraw_done20
    ldr r0, [r5, #4]
    add r0, r5, r0
    mov r1, #8
    mov r2, r11
    bl .Ltext
    add r5, r5, #8
.Ldraw_field20:
    ldr r4, [r5], #4
    tst r4, #0x20000000
    movne r10, r6
    moveq r10, r7
    mov r0, r4, lsl #4
    mov r0, r0, lsr #20
    add r0, r10, r0
    mov r1, r4, lsr #8
    and r1, r1, #255
    add r1, r1, r1, lsl #1
    mov r1, r1, lsl #1
    add r1, r1, #8
    mov r2, r11
    and r3, r4, #255
    tst r4, #0x40000000
    bne .Ldraw_name20
    tst r4, #0x10000000
    ldrbne r0, [r0]
    ldreq r0, [r0]
    bl .Lhex
    b .Ldraw_next20
.Ldraw_name20:
    bl .Lbounded_text
.Ldraw_next20:
    subs r9, r9, #1
    bne .Ldraw_field20
    add r11, r11, #8
    b .Ldraw_row20
.Ldraw_done20:
    pop {r4-r5, r9-r10, pc}
.balign 4
.Lread_table20:
.Ltable20a: .word 7, .Lr20str1 - .Ltable20a
    .word 0x004c0002
    .word 0x48a00306
    .word 0x00100b08
    .word 0x00401508
    .word 0x00041f02
    .word 0x18c32302
    .word 0x18c82702
.Ltable20b: .word 5, .Lr20str2 - .Ltable20b
    .word 0x00200108
    .word 0x00240b08
    .word 0x002c1508
    .word 0x00301f02
    .word 0x20182302
.Ltable20c: .word 4, .Lr20str3 - .Ltable20c
    .word 0x00140108
    .word 0x00280b08
    .word 0x001c1508
    .word 0x00181f08
.Ltable20d: .word 5, .Lr20str4 - .Ltable20d
    .word 0x00800208
    .word 0x00840b08
    .word 0x00881408
    .word 0x008c1d08
    .word 0x00902608
.Ltable20e: .word 5, .Lr20str5 - .Ltable20e
    .word 0x08800208
    .word 0x08840b08
    .word 0x08881408
    .word 0x088c1d08
    .word 0x08902608
.Ltable20f: .word 1, .Lr20str6 - .Ltable20f
    .word 0x00340108
    .word 0
.Ltop_table20:
.Ltop20a: .word 4, .Lr20str7 - .Ltop20a
    .word 0x01440f02
    .word 0x01481302
    .word 0x203c1702
    .word 0x20001b02
    .word 0
.Lfile_table20:
.Lfile20a: .word 3, .Lr20str8 - .Lfile20a
    .word 0x00200302
    .word 0x004c0c08
    .word 0x00501508
.Lfile20b: .word 3, .Lr20str9 - .Lfile20b
    .word 0x007c0508
    .word 0x00800e08
    .word 0x00341b08
    .word 0
.Lr20str0: .asciz "EM256 TEST22 READS"
.Lr20str1: .asciz "          O         V         F   R   A"
.Lr20str2: .asciz "D         E         R         T   L"
.Lr20str3: .asciz "Q         A         B         P"
.Lr20str4: .asciz "H"
.Lr20str5: .asciz "J"
.Lr20str6: .asciz "C"
.Lr20str7: .asciz "              B   N   C   T"
.Lr20str8: .asciz "CAP   EARLY"
.Lr20str9: .asciz "LATE                   CMP"
.balign 4
