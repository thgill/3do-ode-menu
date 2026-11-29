@ TEST21: choose the original synchronous read path for expansion logical unit0.
@ Entry replaces Operator2698 CMP r2,#8; r4 already holds relocated D034.
@ r0=data FIFO, r1=destination, r2=count, r3=destination alignment.
@ Do not alter write transfers, byte contents, counts or completion callbacks.
@ Unit0 reaches the existing CleanupDMA byte-drain before alignment processing.
@ Other units and a null DmaWorking replay the displaced CMP and original branch.
.global pio_read_gate
pio_read_gate:
    push {ip}
    ldr ip, [r4, #0x3c]
    cmp ip, #0
    beq .Lpio21_original
    ldrb ip, [ip, #0x36]
    cmp ip, #0
    pop {ip}
    beq .Lbase - 0xd744 + 0x2734
    cmp r2, #8
    b .Lbase - 0xd744 + 0x269c
.Lpio21_original:
    pop {ip}
    cmp r2, #8
    b .Lbase - 0xd744 + 0x269c
