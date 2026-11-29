.syntax unified
.arm
.text
.global marker
marker:
    stmdb sp!, {r0-r3, lr}
    mov r0, #0x2c0000
    ldr r1, color
    ldr r2, pixels
fill:
    str r1, [r0], #4
    subs r2, r2, #1
    bne fill
    ldr r0, mctl
    ldr r1, [r0]
    orr r1, r1, #0x6000
    str r1, [r0]
    ldr r2, delay_count
delay:
    subs r2, r2, #1
    bne delay
    ldmia sp!, {r0-r3, pc}
color: .word 0x7c1f7c1f
pixels: .word 38400
mctl: .word 0x03300008
delay_count: .word 12000000
