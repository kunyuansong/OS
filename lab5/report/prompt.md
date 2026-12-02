# Lab5 提示词汇总

本文件汇总本次用户指令与用于实现、修正各模块的可复现提示词。模块提示词根据实际需求和最终接口整理，属于结构化重述，不作为虚构的逐字对话或已执行虚拟机调试记录。

## 一 用户原始指令与补充约束

1. 继续Lab4聊天记录中的内容，依据lab5.docx和lab5.zip完成Lab5。
2. 用户补充：“我会在虚拟机上模拟，可以直接修改程序不用复杂验证”。因此直接修改真实代码，只做必要的静态检查，不把QEMU评分、双重GDB或截图写成已完成。
3. 沿用此前提交规范：lab5分支，code/保存源码，report/包含report.md、prompt.md和images/。
4. 按用户后续要求，沿用Lab4三位成员顺序划分三部分：第一部分2411241宋坤远，第二部分2410949何翔，第三部分2413121林科融。原模块三、四合为第三部分；保留全部原lab5功能注释，以相应成员学号替换占位。

| 部分 | 完成者 | 保留的原始注释 | 主要工作 |
| --- | --- | --- | --- |
| 第一部分 用户态系统调用 | 2411241 宋坤远 | `lab5 function1` | 系统调用分发、用户库ABI、异常入口与返回、时钟处理及控制台配套修正 |
| 第二部分 用户进程创建与装载 | 2410949 何翔 | `lab5 function2` | PCB扩充、首个用户进程、ELF装载、exec、用户栈及wait回收 |
| 第三部分 进程复制与进程控制 | 2413121 林科融 | `lab5 function3`、`lab5 function4` | fork与地址空间复制、页表回收、exit/yield/kill、调度衔接及资源统计 |


## 二 前序依赖与异常恢复

[PROMPT]
任务：以Lab5原始工程为基础，迁入本组Lab4已经完成的物理内存、页表、内核线程和调度代码，并扩充trapentry.S以支持用户态。直接修改实际文件，保留前序实验标记和当前Lab5结构，不用整个Lab4目录覆盖Lab5。

[RELY]
- RV64、Sv39、4KiB页、三级页表。
- boot_pgdir_va和boot_pgdir_pa；PHYSICAL_MEMORY_OFFSET。
- struct Page以当前Lab5定义为准。
- trapframe有32个通用寄存器槽和status/epc/badvaddr/cause对应的4个CSR槽，实际字段以trap.h为准，共36个机器字。
- 当前工程的SSTATUS_SPP、SSTATUS_SPIE、SSTATUS_SUM、sscratch。
- 原Lab4的best-fit、get_pte、page_insert、page_remove、switch_to与schedule。

[GUARANTEE]
保留page_init、物理页分配回收、页表查找/映射/移除、switch_to、proc_run、schedule接口；实现Lab5的RESTORE_ALL和__alltraps到trap的调用。保留原basic_check/default_check。

[SPECIFICATION]
- Pre-Condition：固件已提供设备树，启动映射能够访问内核，当前Page结构可能与旧实验不同。
- Post-Condition：物理页描述符与可用范围准确；内核代码RX、只读数据R、数据RW；用户/内核异常均可恢复正确SP。
- Case 1：来自S态的异常使用当前内核栈，返回后sscratch保持0。
- Case 2：来自U态的异常用sscratch交换至内核栈，保存用户SP，返回U态前恢复sscratch为内核栈顶。
- Case 3：中间页表分配失败只撤销本次新建资源；同页重映射不改变净引用数。
- Requirements：先恢复CSR和寄存器，最后恢复SP；非叶子PTE不携带用户叶子权限；不能用旧sizeof(Page)计算描述符占用。

## 三 第一部分 用户态系统调用

完成者：2411241 宋坤远。原注释`lab5 function1`。

[PROMPT]
任务：补全kern/syscall/syscall.c和kern/trap/trap.c的用户系统调用路径，检查user/libs/syscall.c的RV64内联汇编。直接在文件中实现，不只给代码片段。保留lab5 function1标记，并将占位署名替换为本组成员信息。

[RELY]
- libs/unistd.h中的SYS_exit/fork/wait/exec/yield/kill/getpid/putc/pgdir。
- current->tf、struct trapframe.gpr、CAUSE_USER_ECALL。
- a0为调用号与返回值，a1至a5为参数；用户封装与内核统一。
- do_exit、do_fork、do_wait、do_execve、do_yield、do_kill、cputchar和print_pgdir。
- trap现有的current->tf切换与PF_EXITING/need_resched尾部检查。

[GUARANTEE]
实现void exception_handler(struct trapframe *tf)、void syscall(void)，以及static int sys_exit/sys_fork/sys_wait/sys_exec/sys_yield/sys_kill/sys_getpid/sys_putc/sys_pgdir(uint64_t arg[])。完善用户sys_*封装，保留其公开签名。

[SPECIFICATION]
### exception_handler
- Pre-Condition：tf描述实际异常现场，当前进程存在时其tf已指向该现场。
- Post-Condition：用户ECALL处理一次，返回入口指向后续指令；正常返回保留用户现场。
- Case 1：CAUSE_USER_ECALL时epc加4并分发syscall。
- Case 2：其他用户态致命异常只终止当前用户进程。
- Case 3：未处理的内核异常保留诊断并panic，不跳过错误继续执行。

### syscall与sys_*适配器
- Pre-Condition：当前trapframe中包含调用号和参数。
- Post-Condition：合法调用转到对应do_*，返回值写入a0；非法编号返回-E_INVAL。
- Case 1：编号越界或空表项不得越界访问。
- Case 2：fork使用当前用户SP并复制前移后的epc，子a0为0。
- Case 3：exit成功不再返回用户调用点；exec成功使用新入口。
- Requirements：用户指针由实际消费层检查，不允许不校验就释放旧mm后再读取指针。

### 用户库
- Pre-Condition：用户程序按公开sys_*接口调用。
- Post-Condition：参数完整送入a0至a5，返回int宽度正确，不写出返回对象边界。
- Requirements：不能无条件读取不存在的变参；不能用64位store写入32位int；内联汇编应正确声明被修改寄存器及memory副作用。

### 时钟与trap尾部
- Pre-Condition：定时器已开启，普通用户进程可能永不主动yield。
- Post-Condition：时间片结束提出调度请求，并在用户返回路径执行调度。
- Requirements：每次时钟异常设置下一事件；不能在DEBUG_GRADE下固定时刻panic中止测试；内核态异常返回不随意抢占正在执行的内核代码。

## 四 第二部分 用户进程创建与装载

完成者：2410949 何翔。原注释`lab5 function2`。

[PROMPT]
任务：实现kern/process/proc.c中的用户程序启动、exec、wait和PCB扩充。在不破坏活动内核栈的前提下，使用通用trap返回路径第一次进入U态。保留lab5 function2标记。

[RELY]
- proc_struct的exit_code、wait_state、cptr/yptr/optr。
- kernel_thread_entry、forkret/forkrets、__trapret和KERNEL_EXECVE宏。
- mm_create、setup_pgdir、mm_map、pgdir_alloc_page、exit_mmap、put_pgdir、mm_destroy。
- elfhdr/proghdr的真实字段、ELF_PT_LOAD与ELF_PF_R/W/X。
- USTACKTOP、USTACKSIZE、VM_READ/WRITE/EXEC/STACK及PTE_U/R/W/X。
- user_mem_check、set_proc_name、wakeup_proc、schedule。

[GUARANTEE]
实现或完善：
```c
static struct proc_struct *alloc_proc(void);
int kernel_thread(int (*fn)(void *), void *arg, uint32_t clone_flags);
static int load_icode(unsigned char *binary, size_t size);
int do_execve(const char *name, size_t len, unsigned char *binary, size_t size);
static int kernel_execve(const char *name, unsigned char *binary, size_t size);
static int user_main(void *arg);
static int init_main(void *arg);
int do_wait(int pid, int *code_store);
```
允许添加一个不返回的汇编帧复制与切换辅助入口。

[SPECIFICATION]
### alloc_proc与kernel_thread
- Pre-Condition：kmalloc和内核页表可用。
- Post-Condition：PCB所有字段具有确定初值；内核线程初始帧可经sret进入S态入口。
- Case 1：分配失败返回NULL/错误码，不发布半成品进程。
- Requirements：独立内核栈；原Lab4字段和新增父子/等待字段同时初始化。

### load_icode
- Pre-Condition：当前进程无旧用户mm；binary在加载期间可读；current->tf可写。
- Post-Condition：独立用户页表与VMA完整，文件段正确复制，BSS清零，用户栈就绪，入口可执行，trapframe指定U态返回。
- Case 1：有效ELF逐段建立用户映射并设置权限。
- Case 2：坏魔数、错误机器类型、越界程序头、filesz大于memsz、用户地址溢出、无效入口应报错。
- Case 3：分配失败回收已完成部分，不能遗留用户页或中间表。
- Requirements：用户栈保留底部guard页；切换satp后刷新TLB；新代码在取指前完成fence.i。

### do_execve与kernel_execve
- Pre-Condition：名称及镜像指针在当前地址空间中合法。
- Post-Condition：成功时保留进程身份但替换映像；首次内核调用能进入__trapret并实际sret到U态。
- Case 1：内核镜像指针在内核映射中，可直接解析。
- Case 2：用户镜像属于旧mm，须在销毁旧mm前保存到内核缓冲区。
- Case 3：旧映像已销毁且装载失败时，当前进程退出，不能恢复不存在的旧用户现场。
- Requirements：不得把普通C调用do_execve误认为已经切换特权级；栈顶最终帧不得破坏仍需返回的C现场。允许源/目标重叠时，复制方向必须安全。

### do_wait
- Pre-Condition：pid为指定子进程或0；可选code_store通过当前地址空间检查。
- Post-Condition：回收一个僵尸子进程并返回0，或无匹配子进程返回-E_BAD_PROC。
- Case 1：僵尸已存在，复制退出码并最终释放PCB/内核栈。
- Case 2：子进程还活着，原子地登记睡眠条件并调度，唤醒后重查。
- Case 3：非法写指针返回错误，不能先摘除子进程导致状态丢失。
- Requirements：父进程等待和退出通知不能产生丢失唤醒；被kill的可中断等待者应能够退出。

### init_main与user_main
- Post-Condition：启动选定用户程序；init持续回收直接子进程及孤儿，检查结束状态后保持存活。
- Requirements：默认exit；支持TEST宏选择其他原配用户程序；内存检查同时考虑SLOB缓存和活跃分配，不用删除断言掩盖资源问题。

## 五 第三部分 进程复制与进程控制

完成者：2413121 林科融。保留原注释`lab5 function3`与`lab5 function4`。

### 3.1 用户进程复制

[PROMPT]
任务：完善proc.c的do_fork/copy_mm，补全vmm.c的dup_mmap与pmm.c的copy_range，审查unmap_range/exit_range及mm_map区间检查。保留lab5 function3标记，基本实现采用立即复制，不实现选做COW。

[RELY]
- alloc_proc、setup_kstack、copy_thread、get_pid、hash_proc、set_links、wakeup_proc。
- mm_count_inc/dec、lock_mm/unlock_mm、CLONE_VM。
- VMA的有序mmap_list；get_pte、pte2page、page2kva、alloc_page和page_insert。
- exit_mmap先撤销全部数据页映射，再清理中间表。

[GUARANTEE]
```c
int do_fork(uint32_t clone_flags, uintptr_t stack, struct trapframe *tf);
static int copy_mm(uint32_t clone_flags, struct proc_struct *proc);
int dup_mmap(struct mm_struct *to, struct mm_struct *from);
int copy_range(pde_t *to, pde_t *from, uintptr_t start, uintptr_t end, bool share);
void unmap_range(pde_t *pgdir, uintptr_t start, uintptr_t end);
void exit_range(pde_t *pgdir, uintptr_t start, uintptr_t end);
```
保留mm_map签名并修正整个区间重叠判断。

[SPECIFICATION]
### do_fork
- Pre-Condition：父进程和现场有效，线程数量未超上限。
- Post-Condition：成功时父得到PID，子a0为0并可以运行；失败时未发布进程且资源不泄漏。
- Case 1：PCB、栈或地址空间任一阶段失败，逆序释放已经取得的资源。
- Case 2：完整准备后在关中断区域一次接入PID表、进程链表和父子关系，然后唤醒。

### copy_mm
- Case 1：父无mm，保持内核线程共享内核页表语义。
- Case 2：CLONE_VM共享mm并维护引用数。
- Case 3：普通fork创建独立mm，复制失败整体回滚。
- Requirements：不混淆mm引用数和物理数据页引用数。

### dup_mmap与copy_range
- Pre-Condition：目标根表存在，用户区间页对齐且合法。
- Post-Condition：VMA边界和权限保持一致，已映射父页对应独立子页且内容一致。
- Case 1：未映射页保持未映射。
- Case 2：目标数据页分配成功但插入失败，应释放该页；更高层负责回收之前已复制部分。
- Requirements：复制完整页；仅复制用户范围；share不等同于COW，基本实现不支持逐页共享。

### 页表销毁与mm_map
- Post-Condition：用户页与空中间表可以完整回收，其他VMA及内核映射不受破坏。
- Requirements：释放中间表前检查全部表项；检测新区间与任意已有VMA的相交，检查加法与对齐溢出，不能只用起点是否在已有区间中判断。

### 3.2 退出 让出与终止

[PROMPT]
任务：实现do_exit/do_yield/do_kill，使其与do_wait、父子树、trap尾部和调度器一致。保留lab5 function4标记。

[RELY]
current、idleproc、initproc、PROC_ZOMBIE、PROC_SLEEPING、WT_CHILD、WT_INTERRUPTED、PF_EXITING；mm_count_dec、exit_mmap、put_pgdir、mm_destroy；wakeup_proc、schedule和local_intr_save/restore。

[GUARANTEE]
```c
int do_exit(int error_code);
int do_yield(void);
int do_kill(int pid);
```

[SPECIFICATION]
### do_exit
- Pre-Condition：当前进程不是idle/init，仍使用自己的内核栈。
- Post-Condition：用户mm引用已释放，退出码已记录，状态为ZOMBIE，父进程已获通知，孤儿移交init，当前执行流不再返回。
- Case 1：mm最后一个引用退出时完整回收；其他共享者仍存在时只减引用。
- Case 2：父进程在WT_CHILD中等待，唤醒父进程。
- Case 3：子进程重新挂到init，已经僵尸的孤儿也要触发init回收机会。
- Requirements：先切到有效内核根表再销毁旧用户页表；不能由退出者释放自己的栈和PCB。

### do_yield
- Post-Condition：need_resched被设置，返回0，由用户trap尾部统一完成调度。

### do_kill
- Pre-Condition：目标由PID查询。
- Post-Condition：合法目标置PF_EXITING，若在可中断睡眠中则唤醒。
- Case 1：无效PID、关键系统进程、僵尸或重复请求返回错误。
- Requirements：不在调用者上下文中直接销毁目标；目标在约定检查点执行退出。

## 六 本次修正与交付提示词

[PROMPT]
依据实际编译诊断和源码审查修正接口问题，补齐报告及运行说明。遵循用户“虚拟机运行、不需要复杂验证”的约束，只执行轻量静态检查。

[RELY]
- 首轮诊断：物理边界宏缺失、free_area的extern/static冲突，以及原测试的故意异常访问诊断。
- 实际源码：用户sd写int、VMA区间漏检、中间页表回收、SLOB缓存和大块分配阶数。
- 原始tools/test_lab5.c、inject.py、grade.sh。
- 官方QEMU v8.2.0源码中的trans_ecall、trans_sret、riscv_raise_exception、riscv_cpu_do_interrupt和helper_sret。

[GUARANTEE]
交付真实修改后的code/；report/report.md、report/prompt.md、report/images/；README说明make、QEMU、评分和双重GDB步骤。

[SPECIFICATION]
- Post-Condition：43个C文件语法检查通过；保留原课程断言；构建和调试命令与当前源码一致。
- Case 1：缺少本地RISC-V后端时，说明检查边界，不把预处理或语法检查写成实际运行。
- Case 2：评分驱动只改善QEMU生命周期与日志，从原grade.sh读取原条件和分数分配，不硬编码PASS或降低验收条件。
- Case 3：报告包含源码阅读和待执行调试步骤，但没有虚构虚拟机分数、截图或个人调试经历。
- Requirements：不执行远程推送直到有明确小组仓库目标；截图由真实虚拟机运行提供；选做COW保持未实现说明。


