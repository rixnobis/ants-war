    .set noreorder
    .set noat
    .section .text.start, "ax", @progbits
    .global _start
    .type _start, @function
_start:
    la      $t0, __bss_start
    la      $t1, __bss_end
1:
    beq     $t0, $t1, 2f
    nop
    sw      $zero, 0($t0)
    b       1b
    addiu   $t0, $t0, 4
2:
    jal     main
    nop
3:
    li      $v0, 1
    lui     $t0, 0x1f80
    sb      $v0, 0x2081($t0)
    b       3b
    nop
