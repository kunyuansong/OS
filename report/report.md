# Lab5 用户程序实验报告

## 一 实验目的与范围

本实验承接 Lab4，完成从内核线程到用户进程的转换，使用户程序通过 `ecall` 请求内核服务，并实现创建、复制、执行、退出和等待回收的完整生命周期。代码实现覆盖文档的四个必做模块；Copy on Write 为扩展练习，本次仍采用普通 fork 的立即复制方式。

本项目按Lab4的三人顺序归为三个部分，分工如下。原实验文档的四个功能模块继续全部保留，其中模块三和模块四合为第三部分。

| 部分 | 完成者 | 保留的原始注释 | 主要工作 |
| --- | --- | --- | --- |
| 第一部分 用户态系统调用 | 2411241 宋坤远 | `lab5 function1` | 系统调用分发、用户库ABI、异常入口与返回、时钟处理及控制台配套修正 |
| 第二部分 用户进程创建与装载 | 2410949 何翔 | `lab5 function2` | PCB扩充、首个用户进程、ELF装载、exec、用户栈及wait回收 |
| 第三部分 进程复制与进程控制 | 2413121 林科融 | `lab5 function3`、`lab5 function4` | fork与地址空间复制、页表回收、exit/yield/kill、调度衔接及资源统计 |

代码保留原有`lab5 function1`至`lab5 function4`标记，并在相应位置填入对应成员学号和姓名；原`YOUR CODE`占位已全部替换，原`update`说明仍保留。原Lab4代码保留原署名。三个部分的划分用于分工，不删除或重新编号课程规定的四个模块。

用户回传的虚拟机截图已确认：GNU编译和镜像生成成功，默认exit程序运行通过，make grade中13个程序的behavior与common均为OK，总分130/130。编译、普通启动和评分截图已加入images目录。另已完成43个C源文件的Clang RV64语法检查。双重GDB分支任务尚未实测，下面保留其操作方法和源码分析，不将课程评分等同于该调试任务已完成。

## 二 本章整体逻辑线

Lab4 已经能创建、调度和切换内核线程，但所有执行仍在 S 态，线程也没有独立用户地址空间。Lab5 依次解决四个问题：用户程序怎样获得内核服务，内核怎样第一次进入用户态，fork 怎样生成独立子进程，以及退出后怎样安全回收资源。

第一条线是系统调用。用户库将调用号置于 a0，将最多五个参数置于 a1至a5，再执行 `ecall`。异常入口保存现场并切换到内核栈；C异常处理把请求交给系统调用分发表，处理结果写回 a0。最后恢复现场并执行 `sret`，用户程序继续执行。

第二条线是首次启动。idle创建init，init创建过渡内核线程user_main。user_main选择嵌入内核的ELF镜像，kernel_execve组织转换，do_execve替换进程映像，load_icode建立用户页表、装入代码和数据、清零BSS、创建用户栈并设置入口与返回状态。最后主动走通用异常返回路径，第一次进入U态。

第三条线是进程复制。do_fork负责控制块、独立内核栈和初始现场；copy_mm决定共享整个mm还是创建独立mm；dup_mmap复制逻辑区间，copy_range复制实际数据页。子进程从相同用户调用点恢复，但a0为0；父进程得到子进程PID。

第四条线是退出回收。do_exit在退出进程仍有内核栈可用时释放用户地址空间、记录退出码、进入僵尸态、唤醒父进程并移交孤儿。do_wait在父进程上下文中释放子进程内核栈和PCB，防止退出者释放自己正在使用的栈。

```text
idle → init → user_main → kernel_execve → do_execve → load_icode
                                                        ↓
                         __trapret → sret → 用户程序
                                               ↓ ecall
                    __alltraps → trap → syscall → do_*
                                               ↓
                      恢复现场 → sret → 用户程序继续
```

## 三 前序实验依赖

继承已完成Lab4工程的best-fit分配、物理内存初始化、get_pte/page_insert/page_remove、内核分段权限、启动入口、链接脚本和switch_to。当前Lab5的Page结构比早期实验更完整，描述符区域始终用当前`sizeof(struct Page)`计算，不能直接复制旧描述符数组大小。

Sv39的非叶子项只表示下一张页表，不设置U/R/W/X叶子权限。用户权限设置在最终叶子PTE中，内核叶子不设置U。复制进程根表时只共享已有内核映射，用户低地址部分再单独建立。

原Lab3的纯内核RESTORE_ALL扩充为双向返回。进入异常时，sscratch为0表示来自S态，继续用当前内核栈；sscratch非0表示来自U态，交换得到内核栈，并将用户SP保存到trapframe。返回U态前把内核栈顶写回sscratch，再最后恢复用户SP；返回S态时保持sscratch为0。

## 四 第一部分 用户态系统调用

完成者：2411241 宋坤远。对应原注释`lab5 function1`。

### 4.1 异常与参数约定

`exception_handler`只在CAUSE_USER_ECALL时进入syscall分发，先把epc加4。ECALL本身固定为32位指令，即使启用了压缩指令，也不能把这里的步长误写成2。硬件保存的sepc指向ECALL本身，跳过它是软件职责。

`syscall`使用无符号宽度检查系统调用编号，越界或表项为空时返回`-E_INVAL`。这样负编号转换为大无符号数后也不会索引到表前方。返回值先按有符号整数扩展，再写回RV64的a0。

| 接口 | 内核动作 |
| --- | --- |
| sys_exit | do_exit，成功后不返回 |
| sys_fork | 用当前用户SP和trapframe创建子进程 |
| sys_wait | 校验退出码指针，等待并回收子进程 |
| sys_exec | 将name、len、binary和size交给do_execve |
| sys_yield | 设置need_resched |
| sys_kill | 设置目标PF_EXITING并按需唤醒 |
| sys_getpid | 返回current的PID |
| sys_putc | 使用内核控制台输出单个字符 |
| sys_pgdir | 打印当前地址空间页表 |

用户程序不能直接调用SBI控制台服务。用户cprintf仍由用户库格式化文本，但每个字符通过sys_putc进入内核输出。

### 4.2 用户库ABI修正

原骨架的变参syscall无论实际传入多少参数，都读取五个`va_arg`；无参系统调用也会读取不存在的参数。更严重的是，它把a0通过64位`sd`写进32位`int ret`对象，可能覆盖邻接栈数据，且没有完整描述被汇编改写的参数寄存器。

本次改为固定参数数量，未使用的参数显式传0；使用a0至a5固定寄存器变量和读写操作数，声明memory clobber，最后在C中将a0转换为int。这样寄存器约定、返回宽度和编译器可见的副作用一致。

### 4.3 异常隔离与时钟

用户态非法取指、非法指令和访问异常终止当前用户进程；内核态未处理异常仍panic，防止掩盖内核错误。没有继续沿用Lab4中“非法指令后跳过继续执行”的演示逻辑，否则会把用户程序的权限错误当成正常执行。

时钟每次重新设置下一事件，累计100个tick后设置need_resched。trap仅在从用户态进入的返回路径上进行调度；内核处理过程中只积累调度请求。这样自旋用户程序也会让出CPU，父进程才能执行kill。DEBUG_GRADE不再在固定tick直接panic，以免中断正常进程控制测试。

## 五 第二部分 用户进程创建与装载

完成者：2410949 何翔。对应原注释`lab5 function2`。

### 5.1 alloc_proc和kernel_thread

alloc_proc清零PCB，设置UNINIT、PID为-1、共享内核根页表，初始化管理节点。新增加的exit_code、wait_state和父子兄弟指针也随之得到初值。

kernel_thread把函数和参数分别置于s0和s1，入口设为kernel_thread_entry，构造允许返回到S态的初始状态，再复用do_fork。每个进程有独立内核栈，用户进程还拥有独立用户栈。

### 5.2 init_main与user_main

init_main创建user_main，再循环do_wait回收所有用户进程和被收养的孤儿。全部结束后检查进程数、父子关系、进程链表以及资源计数，最后保持init存活。

user_main通过KERNEL_EXECVE宏选择嵌入镜像；默认选择exit，`make build-hello`等目标会通过TEST宏更换选择。宏使用链接器生成的ELF镜像起始地址和长度，不依赖磁盘文件系统。

### 5.3 load_icode

加载前检查ELF魔数、64位小端格式、RISC-V机器号、可执行类型、程序头项大小与表范围。对每个PT_LOAD检查文件范围、filesz不大于memsz、用户地址边界及溢出，防止越界读镜像或映射内核地址。

按段创建VMA，把ELF权限转换为用户叶子权限；逐页分配并清零，再拷贝文件实际覆盖的字节。因此段内未初始化区域和BSS自然保持0。入口必须落在可执行VMA中。用户栈设置在USTACKTOP以下，底部留一页不映射作为guard，其余页面预先分配；本次不实现按需增长或换页。

成功后设置trapframe的用户SP、ELF入口、SPIE以及SPP=0，切换satp并刷新TLB，使用fence.i使新写入的代码对取指可见。错误路径按“用户数据页、用户中间页表、根表、VMA和mm”的顺序完整回收。

### 5.4 do_execve与首次返回路径

do_execve先校验并保存名称。若调用者已有用户mm，先把用户提供的ELF复制到内核缓冲区，再销毁旧mm，防止释放地址空间后继续读取旧用户指针。内核线程使用内核镜像地址，可直接读取。装载失败在旧映像已不可恢复时进入do_exit。

kernel_execve不是普通地调用do_execve后返回。它在当前内核栈上准备临时trapframe，成功装载后关闭中断，通过新增汇编kernel_execve_ret把最终帧放到内核栈顶并跳到__trapret。复制由高地址向低地址进行，允许源和目标在同一栈内重叠；不会再通过已被覆盖的C调用帧返回。最后RESTORE_ALL恢复寄存器，sret依据SPP=0进入U态。

### 5.5 do_wait

pid为0表示任意子进程，正数表示指定直接子进程；不存在匹配子进程时返回`-E_BAD_PROC`，不在循环中无限等待。退出码指针在写入之前检查用户权限和栈guard边界。

若找到僵尸子进程，复制退出码、从PID哈希和进程树摘除、释放内核栈与PCB。若有匹配的活动子进程，则在关中断区间设置SLEEPING和WT_CHILD，之后调度。退出者唤醒父进程，父进程重新扫描；检查条件和登记睡眠之间不存在可丢失通知的间隙。

## 六 第三部分 进程复制与进程控制

完成者：2413121 林科融。对应原注释`lab5 function3`与`lab5 function4`，合并进程复制和其余进程控制两个模块。

### 6.1 do_fork

创建流程为PCB、内核栈、地址空间、trapframe、PID与关系发布，最后唤醒为RUNNABLE。未准备完整的进程不进入可调度状态。失败按获取资源的逆序回收。

子进程trapframe复制父进程已前移的epc，a0置0，用户SP继承。context.ra指向forkret，context.sp指向构造帧，因此首次调度会走异常返回到用户调用点。父进程系统调用返回子PID。

### 6.2 copy_mm和dup_mmap

父进程没有用户mm时，新内核线程继续共享内核页表。CLONE_VM共享整个mm并增加其引用计数；普通fork创建新mm、根表和有序VMA，再复制数据页。复制期间使用原mm锁，失败后由copy_mm统一撤销已完成部分。

dup_mmap保留每个VMA的边界和标志。源页表中尚无映射的页不会被强行分配；已映射页由copy_range分配新物理页、复制完整页内容并建立目标映射。父子虚拟地址可相同，但物理数据页独立。本次copy_range的share参数不启用逐页共享，CLONE_VM在copy_mm中处理，不冒充COW实现。

### 6.3 页表回收

exit_mmap先遍历全部VMA撤销用户数据映射，再释放空的中间页表。exit_range每次检查整张表是否为空，不能仅因某一个VMA范围清空就释放仍被其他VMA使用的表。只回收用户范围，复制在根表中的内核映射始终保留。

mm_map原骨架依赖find_vma(start)，但find_vma只返回包含start的VMA，会漏掉“新区域起点在空洞中，后半部覆盖已有区间”的情况。现在检查所有相交区间，并在ROUNDUP之前检查长度和地址上界。

### 6.4 退出 让出与终止

`do_exit`禁止idle和init退出。退出用户进程先切换内核根页表，再减少mm引用；只有最后一个引用退出时销毁用户映射。随后变成ZOMBIE、记录退出码、唤醒等待子进程的父进程，将自己的子进程转交init，最后调度且不能再返回。

`do_yield`只设置need_resched。用户态trap的尾部统一执行调度，避免系统调用内部和异常返回各自调度一次。

`do_kill`检查PID、系统关键进程、僵尸态和重复退出标志，成功时置PF_EXITING。如果目标在可中断等待中则唤醒，让它获得运行机会并退出。没有在调用者上下文中直接释放目标资源。

状态关系为：

```text
UNINIT → RUNNABLE → SLEEPING
              ↑        ↓ 事件唤醒
              └────────┘
RUNNABLE → ZOMBIE → 父进程wait回收
```

RUNNABLE同时涵盖就绪和当前运行，current决定实际占有CPU的进程。ZOMBIE保留退出码、PCB和内核栈，用户地址空间可以先回收。

## 七 spec与prompt的设计

提示词采用Lab4约定的四段结构，完整文本放在prompt.md。[PROMPT]明确任务文件与修改范围；[RELY]列出工程真实接口；[GUARANTEE]列出交付函数；[SPECIFICATION]说明前置条件、后置条件、不同分支及资源回收要求。

第一部分（原模块一）以“寄存器约定与异常返回闭合”为规格核心，覆盖合法编号、非法编号和用户异常。第二部分（原模块二）以“ELF装载成功后能够sret进入U态”为核心，另列坏镜像、内存不足、旧映像回收和wait睡眠唤醒。第三部分中，原模块三要求fork返回值、地址空间独立和失败资源守恒，原模块四要求退出后不可返回、父进程能收到通知、孤儿被接管，并规定kill标志由目标执行流消费。

提示词中用行为约束描述结果，不要求AI凭空使用旧版x86的cr3、iret等接口。前序依赖也按当前RV64代码和数据结构移植。

## 八 与AI协作时发现的问题及处理

以下是本次实际源码检查与语法检查中发现的问题，不作为虚构的虚拟机调试经历。

| 情景与证据 | 分析和修改 |
| --- | --- |
| 原用户syscall用sd写int返回值，还无条件读五个变参 | 改为固定参数与固定寄存器约束，消除写越界与变参越界读取 |
| 继承pmm后首次语法检查报告缺少KERNEL_BEGIN_PADDR、PHYSICAL_MEMORY_END | 对照Lab4补齐物理边界宏，保留Lab5的用户布局和Page结构 |
| 原default_pmm.h声明free_area为extern，继承实现为static | 保持Lab5头文件接口，将定义改为全局，原basic_check/default_check不改 |
| 原mm_map只查询起点，可能漏掉后方重叠 | 遍历有序VMA验证整个新区间，先做地址加法边界检查 |
| 原exit_range的局部判断不足以证明整张中间表为空 | 对每张待释放表检查全部项，避免误释放或泄漏 |
| spin测试存在无限循环的用户子进程 | 补上时钟调度请求和用户态trap尾部调度，避免沿用纯协作逻辑 |
| 在活动C调用链中写栈顶trapframe可能覆盖返回现场 | 使用临时帧和不返回的汇编复制切换，支持重叠并直接进入__trapret |
| SLOB缓存arena且原kallocated恒为0，原始页数比较无法说明资源守恒 | 维护存活分配字节和arena页数，比较空闲页加缓存页及存活字节，区分缓存与未释放对象 |

后续虚拟机反馈：GNU编译和镜像生成已成功，普通启动到达init收尾后持续打印`K>`。检查发现，SBI无输入返回负值，而cons_getc约定无输入返回0；原驱动直接转发负值，导致getchar提前返回、readline立即退出，外层循环反复打印提示符。现已在cons_getc把负值统一转换为0，保持getchar等待输入。用户后续截图确认修正后正常停在单个`K>`等待输入，同时exit pass和init check memory pass均已输出；随后完整评分13项全部通过，总分130/130。

SLOB的大块分配阶数也修正为向上取整，避免8193字节等申请只获得8192字节。内存检查同时约束活跃对象和缓存外物理页，未删除内存守恒断言来回避问题。

本地43个C文件的RISC-V语法检查最终通过。为检查原测试源码，单独抑制了已知故意空指针访问、数组越界测试及旧static_assert宏的诊断；这些源测试未改。macOS自带Clang的RISC-V汇编后端不可用，因此本地检查只覆盖C语法。后续用户回传的虚拟机截图补充确认了完整GNU编译、链接、QEMU普通启动和13项评分通过。

## 九 用户程序何时进入内存

编译阶段，Makefile先生成obj/__user_程序名.out，再以二进制输入链接到内核镜像，产生_binary_obj___user_*符号。QEMU启动装入内核镜像时，这些用户ELF文件的字节也随镜像进入物理内存。此时它们还是内核中的镜像数据，并非已完成用户地址映射的运行进程。

运行阶段，user_main选中镜像，load_icode解析ELF、分配用户页并复制段数据，才形成独立的用户运行地址空间。因此要区分“文件镜像已在内存”和“用户程序已被装载执行”。

常用操作系统通常从文件系统取得可执行文件，并结合按需分页、页缓存、共享代码页和动态链接完成exec。实验将镜像直接嵌入内核，简化了文件系统、存储驱动和动态链接依赖，便于聚焦用户进程和特权切换，但更换程序通常需要重新构建内核，内存利用也较粗糙。

## 十 双重GDB分支任务

### 10.1 实测状态与环境

双重GDB分支任务当前仅完成方法准备与QEMU v8.2.0固定版本源码阅读，尚未在虚拟机实测；普通QEMU启动及课程评分已通过。虚拟机应记录GNU工具链、QEMU版本、QEMU源码提交和GDB版本。若课程提供了带符号的QEMU构建，沿用它；普通发行版QEMU可能剥离符号，不能直接用来进行Host源码单步。

Guest GDB调试ucore，Host GDB调试Linux进程QEMU，两者架构和符号对象不同。Host使用宿主架构GDB；Guest使用riscv64-unknown-elf-gdb或gdb-multiarch。

### 10.2 Guest侧操作

先在code目录执行make build-exit。按code/README.md的步骤启动make debug和make gdb，在kernel_execve_ret停住后add-symbol-file obj/__user_exit.out。使用user/libs/syscall.c第15行的硬件断点，继续到用户系统调用附近，结合反汇编单步到实际ecall指令，记录PC与a0至a5。

因为用户syscall是内联函数，可能有多个对应地址。不能照抄指导书示例的0x800104；必须以当前ELF反汇编为准。内核和用户库都有系统调用相关符号，仅break syscall可能断到内核函数，所以要使用用户源文件位置。

观察返回时选择会返回的调用，例如putc或getpid。在ecall前记录用户PC，Guest执行si后应进入内核异常入口。内核exception_handler处理后epc应等于原PC加4。然后在lab5_sret设置条件断点，检查SPP=0、sepc和sscratch，再si回到用户态。exit成功后不会回到原调用点，不适合观察这一步。

### 10.3 Host侧操作

一种便于复现且不依赖attach权限的方法，是用Host GDB直接启动带符号QEMU：

```bash
gdb --args /实际路径/qemu-system-riscv64 \
  -machine virt -m 128M -smp 1 -nographic -bios default \
  -kernel bin/ucore.img -gdb tcp::1234 -S
```

在Host GDB执行run，在另一终端连接Guest GDB并让ucore停在选定ecall之前。此时Host仍显示Continuing，先在Host按Ctrl+C，再设置：

```gdb
break riscv_raise_exception if exception == 8 && env->priv == 0
break riscv_cpu_do_interrupt
continue
```

随后回Guest执行si。Host命中后，沿异常生成与分发查看环境状态。riscv_cpu_do_interrupt会处理时钟和SBI等其他异常，必要时对实际函数局部变量、exception_index和env->priv加条件，避免把非目标异常当成观测对象。

执行返回前，Guest停在lab5_sret，Host按Ctrl+C并禁用已完成的异常断点，改为：

```gdb
break helper_sret
continue
```

Guest再次si，Host应进入sret helper。检查env->sepc、env->mstatus与env->priv，观察恢复后的返回地址与模式。每次Host停住时Guest可能还在等待远程响应；继续Host后Guest的单步才会完成，这是两层调试器协作的结果。

### 10.4 QEMU关键源码流程

本次阅读QEMU官方v8.2.0源码。函数路径随版本可能移动，新版常在target/riscv/tcg下，实际调试应以本机源码为准。

| 源码 | 关键职责 |
| --- | --- |
| target/riscv/insn_trans/trans_privileged.c.inc 中trans_ecall | 翻译ecall，生成异常路径；此版本先用U_ECALL统一编码 |
| target/riscv/op_helper.c 中riscv_raise_exception | 设置exception_index，通过执行循环退出和状态恢复进入异常处理 |
| target/riscv/cpu_helper.c 中riscv_cpu_do_interrupt | 按实际特权级修正ecall原因，检查委派，设置异常CSR和目的特权级 |
| trans_privileged.c.inc 中trans_sret | 生成对sret helper的调用，并结束当前TB，不继续旧的直接链 |
| op_helper.c 中helper_sret | 校验执行权限和返回地址，恢复中断状态与特权级，返回sepc |

对被委派到S态的U态ECALL，do_interrupt设置scause、sepc和stval，将原SIE保存到SPIE，原模式写入SPP，清SIE，将PC指向stvec，并切换到S态。QEMU在这里模拟的是硬件陷入动作，不会自动替ucore保存全部通用寄存器；后者由__alltraps完成。返回时helper_sret根据SPP恢复目标模式，SIE取SPIE，SPIE置1并清SPP，返回sepc，由翻译后的执行流更新PC。

### 10.5 TCG与此前地址翻译实验

TCG把Guest指令译为中间表示，再生成宿主机可执行代码，并以Translation Block缓存。必须区分“翻译Guest指令”与“执行翻译代码”。trans_ecall、trans_sret主要发生在TB生成阶段，而异常helper和CPU状态更新发生在执行阶段；缓存命中时不会再次经过所有翻译函数。

因此翻译函数断点不触发，不一定代表ecall没有执行。可以在首次运行前设置翻译断点，或者重新启动以获得冷缓存；观察运行时则优先使用riscv_raise_exception和helper_sret。不要为了强求翻译断点而把同一ecall重复触发当成实验结果。

此前的地址翻译实验也涉及TCG：Guest访存指令经过翻译后，执行生成的内存访问路径；软件TLB未命中时进入慢路径和页表遍历。TCG的“指令转换”与MMU的“虚拟地址转换”是不同层次，但会在同一条访存指令上相遇。TB缓存与软件TLB也分别缓存不同内容。

### 10.6 调试经历记录

待虚拟机实际操作后填写：遇到的问题、两层GDB各自停在哪、当时参数和CSR、提出给AI的问题、采纳的建议、修改后的现象与截图位置。当前没有完成双重调试，不将“翻译断点未触发”“忘记符号表”等常见问题写成本组已发生的经历。

## 十一 验证计划与结果记录

### 11.1 当前检查

| 检查 | 状态 |
| --- | --- |
| 43个C源文件RV64语法检查 | 已通过 |
| GNU汇编与完整链接 | 用户虚拟机成功生成bin/kernel和bin/ucore.img |
| 普通QEMU启动及exit示例 | exit pass、waitpid 3 ok、init check memory pass |
| 原配13组课程评分 | 全部behavior OK、common OK，总分130/130 |
| 双重GDB的ecall/sret观察 | 待虚拟机运行 |
| 真实截图 | 编译、普通启动及完整评分截图已保存 |

### 11.2 虚拟机执行顺序与结果

```bash
cd code
make clean
make -j2
make qemu
# Ctrl+A，再X退出
make grade
```

采用riscv64-linux-gnu工具链时，在每条make命令后追加GCCPREFIX=riscv64-linux-gnu-。记录首次失败的完整构建信息或trapframe，不只保留最终make错误码。评分副本保留在/tmp/lab5_grade，下一次评分前保存日志。

| 程序 | 验收重点 | 实测 |
| --- | --- | --- |
| badsegment | 非法用户内存访问隔离 | behavior OK、common OK，10/10 |
| divzero | RISC-V整数除零结果与退出 | behavior OK、common OK，10/10 |
| softint | 用户程序正常退出和回收 | behavior OK、common OK，10/10 |
| faultread | 空地址读取终止用户进程 | behavior OK、common OK，10/10 |
| faultreadkernel | 用户读取内核地址被阻止 | behavior OK、common OK，10/10 |
| hello | 输出、PID与用户库 | behavior OK、common OK，10/10 |
| testbss | BSS清零和边界访问 | behavior OK、common OK，10/10 |
| pgdir | 当前用户页表输出 | behavior OK、common OK，10/10 |
| yield | 主动让出CPU后继续执行 | behavior OK、common OK，10/10 |
| badarg | wait参数合法性 | behavior OK、common OK，10/10 |
| exit | fork、退出码、waitpid与重复wait | behavior OK、common OK，10/10 |
| spin | 时钟抢占、kill与wait | behavior OK、common OK，10/10 |
| forktest | 32个子进程创建及完整回收 | behavior OK、common OK，10/10 |

原grade.sh的default_check对每个程序分配行为7分与公共输出3分，共13组。用户回传的make grade截图中，每项均为behavior OK和common OK，13项各10/10，最终Total Score: 130/130，命令正常返回shell。日志保留在虚拟机/tmp/lab5_grade目录。badsegment、faultread等允许用户程序因预期异常退出，不能把内核panic当成成功。该评分结论覆盖当前课程评分条件，不代替双重GDB、COW或其他未纳入测试的功能验证。

### 11.3 用户回传的实测截图

反馈记录日期为2026年12月2日。虚拟机终端显示工作目录为~/riscv-lab/lab5/code，编译工具前缀为riscv64-unknown-elf-。当前截图未提供GCC、QEMU和GDB具体版本，不据文件夹名称推定实际执行版本。

编译完成后成功链接bin/kernel，并通过objcopy生成bin/ucore.img。testbss.c中的数组越界编译警告来自原配测试故意触发的边界访问，没有阻止构建。

![GNU编译和镜像生成成功](images/01_build.png)

默认exit程序完成fork、子进程执行、退出码传递和waitpid回收，输出exit pass及init check memory pass，最后等待控制台输入。

![exit程序和内存检查通过](images/02_exit.png)

完整评分13项全部通过，最终得分130/130。spin和forktest分别通过当前测试中的自旋终止与32个子进程回收条件。

![13项课程评分全部通过 总分130分](images/03_grade.png)

双重GDB的ecall、sret及TCG观察截图仍待实际调试后补充。

## 十二 对应操作系统原理的知识点

| 实验知识点 | 原理对应 | 联系和差异 |
| --- | --- | --- |
| ecall和sret | 系统调用与特权级隔离 | 本实验使用a0传号的课程ABI，不能与Linux的a7约定混用 |
| trapframe与context | 异常现场和进程上下文 | 前者保存异步中断所需完整状态，后者按函数调用约定保存切换状态 |
| VMA与页表 | 逻辑地址空间与硬件映射 | VMA说明允许访问的区间和属性，PTE落实实际物理页及权限 |
| ELF与exec | 程序装载和进程映像替换 | exec保留进程身份，替换执行映像，不额外创建PID |
| fork与CLONE_VM | 进程复制与线程共享 | 普通fork复制数据页，CLONE_VM共享mm；二者都需要独立内核栈 |
| wait和exit | 父子同步、僵尸态与资源回收 | exit先回收用户内存，wait才能回收退出者仍使用过的内核栈 |
| PF_EXITING | 延迟执行终止请求 | 设置请求不等于立即释放目标进程，需目标运行至检查点 |
| 时钟调度 | 抢占与响应性 | 本实验在用户返回边界处理请求，没有实现多核或复杂优先级策略 |
| 引用计数与TLB刷新 | 共享资源生命周期与地址翻译一致性 | 共享mm计数与数据页映射计数是不同层次，修改页表后还要处理缓存 |

