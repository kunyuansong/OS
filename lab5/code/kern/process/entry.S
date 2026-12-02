.text
.globl kernel_thread_entry
kernel_thread_entry:        # void kernel_thread(void)
	move a0, s1
	jalr s0

	jal do_exit

#lab5 function2 2410949 何翔 第二部分 用户进程创建与装载
# a0 = temporary trapframe, a1 = final frame at the kernel stack top.
# Destination is at or above source. Never use the overwritten caller frames.
.globl kernel_execve_ret
kernel_execve_ret:
    li t0, 35 * 8
1:
    add t1, a0, t0
    ld t2, 0(t1)
    add t1, a1, t0
    sd t2, 0(t1)
    addi t0, t0, -8
    bgez t0, 1b
    move sp, a1
    j __trapret
