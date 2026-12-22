/* Ant startup: clears .bss, plants the exception vector, runs C++ constructors, calls main. */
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
    /* An exception lands at 0x80000080. Jump from there to ants_exception_entry. */
    la      $t0, ants_vector
    lui     $t1, 0x8000
    lw      $t2, 0($t0)
    lw      $t3, 4($t0)
    sw      $t2, 0x80($t1)
    lw      $t2, 8($t0)
    sw      $t3, 0x84($t1)
    lw      $t3, 12($t0)
    sw      $t2, 0x88($t1)
    sw      $t3, 0x8c($t1)

    la      $s0, __init_array_start
    la      $s1, __init_array_end
3:
    beq     $s0, $s1, 4f
    nop
    lw      $t0, 0($s0)
    nop
    jalr    $t0
    addiu   $s0, $s0, 4
    b       3b
    nop
4:
    jal     main
    nop
5:
    li      $v0, 1
    lui     $t0, 0x1f80
    sb      $v0, 0x2081($t0)
    b       5b
    nop

ants_vector:
    lui     $k0, %hi(ants_exception_entry)
    addiu   $k0, $k0, %lo(ants_exception_entry)
    jr      $k0
    nop

ants_exception_entry:
    mfc0    $a0, $13
    mfc0    $a1, $14
    mfc0    $a2, $8
    la      $gp, __global_pointer$
    lui     $sp, 0x801f
    ori     $sp, $sp, 0xffd0
    jal     ants_on_exception
    srl     $a0, $a0, 2
    b       5b
    nop
