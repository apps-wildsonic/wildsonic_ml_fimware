    .syntax unified
    .thumb

    .section .text
    .global arm_bitreversal_32
    .type arm_bitreversal_32, %function
    .thumb_func
arm_bitreversal_32:
    adds    r3, r1, #1
    cmp     r3, #1
    it      ls
    bxls    lr
    stmdb   sp!, {r4, r5, r6, r7, r8, r9}
    adds    r1, r2, #2
    lsrs    r3, r3, #2

arm_bitreversal_32_0:
    ldrh.w  r8, [r1, #4]
    ldrh.w  r9, [r1, #2]
    ldrh    r2, [r1, #0]
    ldrh.w  ip, [r1, #-2]
    add     r8, r0
    add     r9, r0
    add     r2, r0
    add     ip, r0
    ldr.w   r7, [r9]
    ldr.w   r6, [r8]
    ldr     r5, [r2, #0]
    ldr.w   r4, [ip]
    str.w   r6, [r9]
    str.w   r7, [r8]
    str.w   r5, [ip]
    str     r4, [r2, #0]
    ldr.w   r7, [r9, #4]
    ldr.w   r6, [r8, #4]
    ldr     r5, [r2, #4]
    ldr.w   r4, [ip, #4]
    str.w   r6, [r9, #4]
    str.w   r7, [r8, #4]
    str.w   r5, [ip, #4]
    str     r4, [r2, #4]
    adds    r1, #8
    subs    r3, #1
    bne     arm_bitreversal_32_0
    ldmia.w sp!, {r4, r5, r6, r7, r8, r9}
    bx      lr
    .size arm_bitreversal_32, .-arm_bitreversal_32

    .global arm_bitreversal_16
    .type arm_bitreversal_16, %function
    .thumb_func
arm_bitreversal_16:
    adds    r3, r1, #1
    cmp     r3, #1
    it      ls
    bxls    lr
    stmdb   sp!, {r4, r5, r6, r7, r8, r9}
    adds    r1, r2, #2
    lsrs    r3, r3, #2

arm_bitreversal_16_0:
    ldrh.w  r8, [r1, #4]
    ldrh.w  r9, [r1, #2]
    ldrh    r2, [r1, #0]
    ldrh.w  ip, [r1, #-2]
    add.w   r8, r0, r8, lsr #1
    add.w   r9, r0, r9, lsr #1
    add.w   r2, r0, r2, lsr #1
    add.w   ip, r0, ip, lsr #1
    ldr.w   r7, [r9]
    ldr.w   r6, [r8]
    ldr     r5, [r2, #0]
    ldr.w   r4, [ip]
    str.w   r6, [r9]
    str.w   r7, [r8]
    str.w   r5, [ip]
    str     r4, [r2, #0]
    ldr.w   r7, [r9, #4]
    ldr.w   r6, [r8, #4]
    ldr     r5, [r2, #4]
    ldr.w   r4, [ip, #4]
    str.w   r6, [r9, #4]
    str.w   r7, [r8, #4]
    str.w   r5, [ip, #4]
    str     r4, [r2, #4]
    adds    r1, #8
    subs    r3, #1
    bne     arm_bitreversal_16_0
    ldmia.w sp!, {r4, r5, r6, r7, r8, r9}
    bx      lr
    .size arm_bitreversal_16, .-arm_bitreversal_16
