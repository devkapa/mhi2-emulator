@ A small program of our own for the emulated board: writes to the console port, so that a build can be checked without any firmware.
@ arm-none-eabi-as -mcpu=cortex-a9 -o t.o selftest.s && arm-none-eabi-objcopy -O binary t.o selftest.bin
        .arm
        ldr   r1, =0x70006300
        adr   r2, text
1:      ldrb  r0, [r2], #1
        cmp   r0, #0
        beq   3f
2:      ldr   r3, [r1, #0x14]
        tst   r3, #0x20
        beq   2b
        str   r0, [r1]
        b     1b
3:      b     3b
        .ltorg
text:   .asciz "self-test ok\r\n"
