# runtime_rv.s - RISC-V runtime stubs for nccl-cc
#
# Provides: _start, putchar, print_int, exit
# Links with compiled output to create standalone executables.
#
# Lesson 93: Standard library stubs via Linux syscalls

.text

# _start: entry point, calls main(), then exit(result)
.globl _start
_start:
    call main
    mv a0, a0         # return value already in a0
    li a7, 93          # syscall: exit
    ecall

# putchar(int ch): write one character to stdout
.globl putchar
putchar:
    addi sp, sp, -16
    sw a0, 0(sp)       # store character on stack
    li a0, 1           # fd = stdout
    mv a1, sp          # buf = &char on stack
    li a2, 1           # len = 1
    li a7, 64          # syscall: write
    ecall
    addi sp, sp, 16
    ret

# print_int(int n): print integer to stdout (recursive)
# handles negative numbers and multi-digit
.globl print_int
print_int:
    addi sp, sp, -16
    sw ra, 12(sp)
    sw s0, 8(sp)
    sw a0, 4(sp)       # save n

    # handle negative
    bge a0, zero, .pi_pos
    li a0, 45           # '-'
    call putchar
    lw a0, 4(sp)
    neg a0, a0
    sw a0, 4(sp)

.pi_pos:
    lw a0, 4(sp)
    li t0, 10
    div t1, a0, t0     # t1 = n / 10
    beqz t1, .pi_single

    # recursively print n/10
    mv a0, t1
    call print_int

.pi_single:
    lw a0, 4(sp)
    li t0, 10
    rem a0, a0, t0     # a0 = n % 10
    addi a0, a0, 48    # convert to ASCII '0'-'9'
    call putchar

    lw ra, 12(sp)
    lw s0, 8(sp)
    addi sp, sp, 16
    ret

# printf_stub: simplified printf supporting %d and %c
# printf(fmt, arg1, arg2, ...)
# For simplicity, only handles: %d (print_int), %c (putchar), literal chars
.globl printf
printf:
    addi sp, sp, -48
    sw ra, 44(sp)
    sw s0, 40(sp)
    sw s1, 36(sp)
    sw s2, 32(sp)
    sw s3, 28(sp)
    # save potential args a1-a5
    sw a1, 0(sp)
    sw a2, 4(sp)
    sw a3, 8(sp)
    sw a4, 12(sp)
    sw a5, 16(sp)

    mv s0, a0          # s0 = fmt string pointer
    addi s1, sp, 0     # s1 = pointer to args on stack
    li s2, 0           # s2 = arg index

.pf_loop:
    lb a0, 0(s0)
    beqz a0, .pf_done

    li t0, 37           # '%'
    bne a0, t0, .pf_char

    # format specifier
    addi s0, s0, 1
    lb a0, 0(s0)

    li t0, 100          # 'd'
    bne a0, t0, .pf_check_c

    # %d: print integer
    slli t0, s2, 2
    add t0, s1, t0
    lw a0, 0(t0)
    addi s2, s2, 1
    call print_int
    j .pf_next

.pf_check_c:
    li t0, 99           # 'c'
    bne a0, t0, .pf_next

    # %c: print character
    slli t0, s2, 2
    add t0, s1, t0
    lw a0, 0(t0)
    addi s2, s2, 1
    call putchar
    j .pf_next

.pf_char:
    # literal character
    li t0, 92           # '\'
    bne a0, t0, .pf_putc

    # check for \n
    addi s0, s0, 1
    lb a0, 0(s0)
    li t0, 110          # 'n'
    bne a0, t0, .pf_putc
    li a0, 10           # newline
.pf_putc:
    call putchar

.pf_next:
    addi s0, s0, 1
    j .pf_loop

.pf_done:
    lw ra, 44(sp)
    lw s0, 40(sp)
    lw s1, 36(sp)
    lw s2, 32(sp)
    lw s3, 28(sp)
    addi sp, sp, 48
    ret
