.syntax unified
.arm
.text
.global marker, f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, record, context, terminal_hold
.macro PTR reg, target
    ldr \reg, 99f
98: add \reg, pc, \reg
    b 97f
99: .word \target - 98b - 8
97:
.endm
marker:
.Lbase:
    b success_gate22
.global terminal_marker
terminal_marker:
    mov r9, r4
    mov r0, #0xe1
    b .Lcapture
f0:
    mov r0, #240
    b .Lcapture
f1:
    mov r0, #241
    b .Lcapture
f2:
    mov r0, #242
    b .Lcapture
f3:
    push {r0-r3, lr}
    mrs r3, cpsr
    push {r3}
    bl history_pointer
    ldr r1, [sp, #8]
    str r1, [r0, #0x34]
    ldr r1, [r0, #0x20]
    orr r1, r1, #4
    str r1, [r0, #0x20]
    pop {r3}
    msr cpsr_f, r3
    pop {r0-r3, lr}
    mov r0, #243
    b .Lcapture
f4:
    mov r0, #244
    b .Lcapture
f5:
    mov r9, r4
    mov r0, #245
    b .Lcapture
f6:
    mov r5, r0
    mov r0, #246
    b .Lcapture
f7:
    mov r5, r0
    mov r0, #247
    b .Lcapture
f8:
    mov r0, #248
    b .Lcapture
f9:
    mov r0, #249
    b .Lcapture
.Lcapture:
    mrs r12, cpsr
    PTR r1, .Lrecord
    mov r2, #0
    str r2, [r1, #8]
    str r2, [r1, #12]
    str r2, [r1, #16]
    str r2, [r1, #20]
    str r2, [r1, #24]
    str r2, [r1, #28]
    str r0, [r1]
    str r12, [r1, #32]
    ldr r2, [r11, #-0x34]
    str r2, [r1, #4]
    cmp r0, #0xf6
    beq .Learly_error
    cmp r0, #0xf7
    beq .Learly_error
    str r8, [r1, #12]
    str r7, [r1, #16]
    cmp r0, #0xf1
    beq .Lprivilege
    str r9, [r1, #8]
    str r5, [r1, #28]
    ldr r2, [sp, #0x148]
    str r2, [r1, #20]
    cmp r0, #0xf8
    beq .Lprivilege
    ldr r2, [sp, #0x170]
    cmp r2, #0x1000
    blo .Lbad_io
    ldr r3, .Lram_limit
    cmp r2, r3
    bhi .Lbad_io
    tst r2, #3
    bne .Lbad_io
    ldr r2, [r2, #0x54]
    b .Lsave_actual
.Lbad_io:
    mvn r2, #0
.Lsave_actual:
    str r2, [r1, #24]
    b .Lprivilege
.Learly_error:
    str r5, [r1, #28]
.Lprivilege:
    and r2, r12, #0x1f
    cmp r2, #0x10
    bne .Lsuper
    PTR r0, .Lsuper
    swi 0x1001d
    b .
.Lsuper:
    mrs r0, cpsr
    orr r0, r0, #0xc0
    msr cpsr_c, r0
    bl file_late_trace
    bl .Lcopy_control
    bl .Lcompare
    bl .Lrender
    mov r0, #0x03400000
    mov r1, #11
terminal_hold:
    str r1, [r0, #0x2c]
    b terminal_hold
.Lram_limit: .word 0x002fff00
.Lfs_offset: .word 0x8768
.Lkernelbase_site: .word 0x7914
.Lcompare:
    push {r4-r11, lr}
    PTR r4, .Lrecord
    mov r0, #0
    str r0, [r4, #36]
    str r0, [r4, #48]
    str r0, [r4, #52]
    str r0, [r4, #56]
    str r0, [r4, #60]
    mvn r0, #0
    str r0, [r4, #40]
    str r0, [r4, #44]
    ldr r0, [r4]
    cmp r0, #0xe1
    bne .Lcompare_done
    ldr r5, [r4, #12]
    ldr r0, .Lfile_size
    cmp r5, r0
    bne .Lcompare_done
    ldr r7, [r4, #8]
    cmp r7, #0x1000
    blo .Lcompare_done
    ldr r0, .Lwhole_limit
    cmp r7, r0
    bhi .Lcompare_done
    tst r7, #3
    bne .Lcompare_done
    ldr r0, [r7, #12]
    str r0, [r4, #56]
    mvn r8, #0
    ldr r9, .Lpoly
    mov r6, #0
    mov r2, #0x03400000
    mov r3, #11
.Lcrc_byte:
    str r3, [r2, #0x2c]
    ldrb r0, [r7, r6]
    eor r8, r8, r0
    mov r1, #8
.Lcrc_bit:
    movs r8, r8, lsr #1
    eorcs r8, r8, r9
    subs r1, r1, #1
    bne .Lcrc_bit
    add r6, r6, #1
    cmp r6, r5
    blo .Lcrc_byte
    mvn r8, r8
    str r8, [r4, #36]
    PTR r6, .Lexpected_header
    mov r5, #0
    mov r8, #0
.Lheader_byte:
    str r3, [r2, #0x2c]
    ldrb r0, [r7, r5]
    ldrb r1, [r6, r5]
    cmp r0, r1
    beq .Lheader_next
    cmp r8, #0
    streq r5, [r4, #44]
    streq r0, [r4, #48]
    streq r1, [r4, #52]
    add r8, r8, #1
.Lheader_next:
    add r5, r5, #1
    cmp r5, #128
    blo .Lheader_byte
    str r8, [r4, #40]
    mov r0, #1
    str r0, [r4, #60]
.Lcompare_done:
    pop {r4-r11, pc}
.Lfile_size: .word 7936
.Lwhole_limit: .word 0x002fe100
.Lpoly: .word 0xedb88320
.Lexpected_header: .incbin "tests/test13-expected-header.bin"
.balign 4
record:
.Lrecord: .space 64
context:
.Lcontext: .space 24
.balign 4
.include "tests/diag_draw20.inc"
.include "tests/diag_bounded20.inc"
.Lfont: .incbin "tests/diag_font12.bin"
.balign 4
.Lmctl: .word 0x03300008
.include "tests/read_trace22.inc"
.include "tests/reads_render22.inc"

.include "tests/file_trace22.inc"

.include "tests/history_analysis22.inc"

.include "tests/success_gate22.inc"
