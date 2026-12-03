# Lab6 提示词与规格
本文件记录用户原始要求、沿用的历史约束，以及与本次实际实现一致的完整模块提示词。模块提示词是可复现的结构化整理，不冒充逐字的多轮聊天记录或虚拟机操作记录。

## 一 前序依赖迁移提示词

[PROMPT]
以提供的Lab6骨架为基础，迁入本组最终Lab5的内存管理、内核线程、用户进程、系统调用及异常返回代码。直接改文件，不只给代码片段。按接口逐项迁移，保留Lab6新增数据结构与用户程序，不用Lab5整个目录覆盖Lab6。

[RELY]
- RV64、Sv39、4KiB页、三级页表，boot_pgdir_va/pa和PHYSICAL_MEMORY_OFFSET。
- Lab5最终best-fit、pmm/vmm、SLOB缓存统计与大块分配修正。
- proc_struct、trapframe、context、forkrets、kernel_execve_ret与__trapret。
- Lab5固定寄存器用户ABI：a0为调用号和返回值，a1至a5为参数。
- Lab6骨架提供proc.h、sched.h、skew_heap.h、priority.c、matrix.c及新增用户封装。

[GUARANTEE]
保留页分配、用户映像装载、fork/exec/wait/exit/yield/kill、内核栈与用户栈往返、用户页表回收、资源守恒断言和控制台无输入约定；支持原Lab6新增的SYS_gettime与SYS_lab6_set_priority。

[SPECIFICATION]
- Pre-Condition：Lab5最终文件可读，Lab6骨架尚有前序实验占位。
- Post-Condition：所有前序必需函数具备真实实现，Lab6字段与程序保留，无前序占位残留。
- Case 1：用户ECALL前移epc四字节，返回值写回a0；非法调用号返回错误。
- Case 2：时钟逻辑保留下一事件和ticks，具体时间片交给Lab6调度类。
- Case 3：ELF装载和fork失败逆序释放资源，退出回收与wait唤醒仍成立。
- Case 4：用户指针不能以32位lw截断，也不能无条件读取缺失的变参。
- Requirements：保留原测试断言；原配评分与注入器从根tools目录使用，避免误用压缩包中kern/process/tools的重复副本。沿用已验证的virt、单核、128MiB、OpenSBI、-kernel启动方式。

## 二 第一部分 调度框架提示词

完成者：2411241 宋坤远。原标记lab6 function1-1和function1-2分别保留。

[PROMPT]
补全并连接Lab6调度框架，更新alloc_proc与interrupt_handler，改写Lab5的schedule总表扫描，保留已有用户trap尾部、进程管理与中断安全语义。新增代码使用lab6 function1标记，原始两处更新分别使用lab6 function1-1与lab6 function1-2，并标注2411241宋坤远。

[RELY]
- proc_struct中的rq、run_link、time_slice、lab6_run_pool、lab6_stride、lab6_priority。
- sched_class与run_queue定义，default_sched_class和stride_sched_class。
- list_init、skew_heap_init、local_intr_save/restore、proc_run、idleproc/current。
- IRQ_S_TIMER、clock_set_next_event、ticks、sched_class_proc_tick。
- 已实现的wait、exit、yield及用户trap返回need_resched检查。

[GUARANTEE]
```c
static struct proc_struct *alloc_proc(void);
void interrupt_handler(struct trapframe *tf);
void sched_init(void);
void wakeup_proc(struct proc_struct *proc);
void schedule(void);
void sched_class_proc_tick(struct proc_struct *proc);
```
保留函数签名，并在kern_init中使sched_init先于proc_init。

[SPECIFICATION]
### alloc_proc
- Pre-Condition：内核堆与内核页表已可用。
- Post-Condition：原Lab5字段初始化不丢失，rq=NULL、run_link自环、time_slice=0、堆节点全部指针为空、stride=0、priority=1。
- Case 1：分配失败返回NULL，不发布进程。
- Requirements：初始化不得提前入队。

### interrupt_handler与tick包装
- Pre-Condition：trapframe来自实际中断，current可能为空。
- Post-Condition：每次S态定时器事件重设下一事件、递增ticks并在current存在时转交调度类。
- Case 1：普通进程由活动类proc_tick消耗时间片。
- Case 2：idle只标记need_resched，不入普通队列。
- Case 3：保留软件中断与未知中断处理，不在这里写死RR或Stride。
- Requirements：中断里提出请求，用户trap返回边界决定切换；不任意抢占内核执行流。

### sched_init
- Post-Condition：全局rq存在且已初始化，MAX_TIME_SLICE为5，输出所选类名。
- Case 1：默认Stride；SCHED=rr选择RR。
- Requirements：编译宏不能被build-*的DEFS命令行覆盖；切换策略前提示make clean。

### wakeup_proc与schedule
- Pre-Condition：单核，修改队列和进程状态时关闭本地中断。
- Post-Condition：运行中进程不留在候选队列，仍可运行的current在调度前重新入队，选中者先出队再运行；无候选时回退idle。
- Case 1：睡眠者唤醒后置RUNNABLE、清wait_state，非current则入队。
- Case 2：重复唤醒RUNNABLE只警告，不重复入队。
- Case 3：current已SLEEPING或ZOMBIE，不重新加入。
- Case 4：只选中自己时可不执行switch_to，但时间片与成员状态仍一致。
- Requirements：清除当前调度请求，正确更新runs与proc_num；通过五个调度接口处理策略，不再扫描proc_list选下一进程。

### 新增系统调用
- Post-Condition：用户gettime_msec和lab6_setpriority沿固定RV64 ABI到达内核；时间与当前100Hz配置一致，优先级0按1处理。
- Requirements：保留原调用号表及非法编号校验，优先级上界由Stride规则限定。

## 三 第二部分 RR完整提示词

完成者：2410949 何翔。原标记lab6 function2保留。

[PROMPT]
在kern/schedule/default_sched.c实现完整RR模块，使用lab6 function2与2410949何翔署名。满足当前框架和原配tools/test_lab6.c，不改测试来迁就实现。

[RELY]
- sched.h定义MAX_TIME_SLICE、run_queue、sched_class。
- proc.h定义rq、run_link、time_slice、need_resched。
- list_init、list_empty、list_add_before、list_del_init、list_next、le2proc与assert。
- 框架已保证单核队列操作时关中断，idle不参加普通调度。

[GUARANTEE]
```c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```
导出default_sched_class，name为RR_scheduler，五个函数指针均完整绑定。

[SPECIFICATION]
### RR_init
- Pre-Condition：rq有效，可能先被memset为0。
- Post-Condition：run_list为空自环，proc_num=0，堆指针为NULL；最大时间片无效时补为MAX_TIME_SLICE，有效配置保留。

### RR_enqueue
- Pre-Condition：proc未入其他队列，run_link已初始化，不是idle。
- Post-Condition：proc位于队尾、rq指向所属队列、proc_num增加1。
- Case 1：time_slice<=0或超过上限，恢复为上限。
- Case 2：合法未用完的time_slice保留，主动yield不自动补满。
- Requirements：重复入队触发断言，不能插坏链表后继续运行。

### RR_dequeue
- Pre-Condition：proc确实属于rq且计数大于0。
- Post-Condition：节点摘除并恢复自环，rq清NULL，proc_num减1。

### RR_pick_next
- Case 1：空队列返回NULL。
- Case 2：返回队首PCB，成员关系与计数不变，由框架出队。

### RR_proc_tick
- Post-Condition：正数时间片减1，耗尽或无效时置need_resched。
- Requirements：不把负数继续递减，不在这里直接schedule。

## 四 第三部分 Stride完整提示词

完成者：2413121 林科融。原标记lab6 function3保留。

[PROMPT]
在kern/schedule/default_sched_stride.c实现Stride，使用已有斜堆，按最小累计stride选择，保持统一调度类接口，保留lab6 function3并署名2413121林科融。正确处理32位回绕、堆键变化、零和超大权重、动态加入与睡眠唤醒。

[RELY]
- uint32_t lab6_stride与lab6_priority，PCB内嵌lab6_run_pool。
- run_queue.lab6_run_pool、proc_num、max_time_slice。
- skew_heap_insert/remove/init，le2proc，assert，current与idleproc。
- 原堆merge通过comp(a,b)==-1判断严格小于。
- 框架在pick_next后立即dequeue选中者，但接口本身也应保持合法堆。

[GUARANTEE]
```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```
导出stride_sched_class，name为stride_scheduler，默认接入sched_init；完善lab6_set_priority。

[SPECIFICATION]
### 比较规则与权重
- Pre-Condition：活动累计值在理论时间轴上的跨度小于2^31。
- Post-Condition：比较器只返回-1、0、1，按模2^32差的最高位判断先后。
- Case 1：stride相等返回0。
- Case 2：靠近UINT32_MAX的值与回绕后的较小数仍按理论顺序比较。
- Requirements：先做无符号减法，不做可能溢出的有符号减法；BIG_STRIDE取2^31-1。权重0当1、超过BIG_STRIDE时限幅，步长floor(BIG_STRIDE/weight)始终大于0。

### 初始化与成员维护
- Post-Condition：init后堆为空且计数0，合法最大时间片保留；入队和出队同步rq、proc_num、堆父子指针。
- Case 1：空堆pick返回NULL。
- Case 2：出队后节点重置，根parent为NULL。
- Case 3：重复入队或错误出队用断言暴露。
- Requirements：不要同时把同一任务当作RR和Stride两个运行队列的成员。

### 动态进程与虚拟时间
- Post-Condition：非当前的新建/唤醒任务在有活动基准时对齐到堆根与仍可运行current中较小的stride，避免陈旧计数破坏比较跨度。
- Case 1：普通current重新入队保留累计stride。
- Case 2：没有其他活动者时保留已有值，后续任务对齐同一基准。
- Case 3：原配mock中current=NULL，保留显式设置的测试stride。
- Requirements：明确该策略不提供无限睡眠补偿，任意外部写坏stride不在保证范围内。

### 选择与计费
- Post-Condition：返回当前最小累计stride者，将其stride增加对应步长；队列成员数量不变。
- Requirements：通过移除、修改、重插维护堆序，不能原地改键后留下不合法堆；框架能够随后删除返回的任意节点。
- Case 1：连续pick仍维护堆序。
- Case 2：time_slice消耗与RR相同，耗尽置调度请求，不直接切换。
- Fairness：持续就绪且使用完整等长片的进程，长期派发次数近似按权重；分析整数截断、有限窗口、主动yield与阻塞的限制。

## 五 检查和交付提示词

[PROMPT]
按用户“虚拟机模拟、无需复杂验证”的约束做必要检查，完善report.md、prompt.md、README与images目录。以本次真实检查为依据，不使用Lab5截图证明Lab6，也不将课程示例数值当实测。

[RELY]
- 原tools/inject.py、test_lab6.c/h、grade.sh，原分值10+10+30+10。
- 原priority.c、matrix.c以及已迁入的其他用户程序。
- 本机只有Clang可作RV64 C语法检查，缺交叉GNU工具链与QEMU。

[GUARANTEE]
提供lab6目录及压缩包，三部分署名一致，原测试文件内容保留；报告覆盖框架六项分析、RR题、Stride比例与回绕证明、spec、prompt、实际问题、知识点及未覆盖内容。

[SPECIFICATION]
- Case 1：C语法检查失败时修复缺失头文件或接口，不删除真实功能与断言。
- Case 2：允许用实际调度器和原配测试做有限宿主逻辑验证，但必须说明未执行RISC-V硬件路径。
- Case 3：沿用Lab5的有界QEMU评分驱动方式，从原grade.sh解析条件和分值，缺行、user panic、kernel panic、超时或构建失败不得判成功。
- Case 4：没有虚拟机实测时明确保留待补状态，不生成虚假截图或60/60结果。
- Requirements：不代替用户提交Git。说明复制到小组仓库lab6目录后按main分支提交。Challenge保持未实现，不以必做检查通过推定扩展完成。

## 六 本次真实反馈

首轮RV64 C语法检查46/47通过，trap.c因Lab6 sched.h不再间接导入proc.h而缺少current/do_exit声明；增加显式头文件后47/47通过。原注入器生成评分副本后48/48通过。

宿主侧使用真实RR/Stride源码和原test_lab6.c，跳过无关的RISC-V memlayout原子汇编依赖并适配输出和panic，原两项断言通过。权重1至5、初值接近回绕点的15万次选择得到10000、20000、30000、40000、50000，队列/堆结构及边界检查通过。它不等同于QEMU计时、用户态抢占或make grade。

初次交付时，Makefile预演核对了递归build-priority仍携带-DSCHED_RR；本机缺少riscv64-unknown-elf-gcc，未完成GNU构建。当时尚无Lab6虚拟机实测；后续回传记录见以下章节。


## 七 虚拟机链接反馈修复提示词

[PROMPT]
用户GNU链接截图出现undefined reference to kernel_execve_ret。核对Lab5已经验证的实现，补回kern/process/entry.S中遗漏的汇编入口，保留kernel_thread_entry和历史署名。检查临时trapframe至最终帧的重叠复制方向与36个RV64机器字布局，跳入__trapret后不得返回原C调用链。同步实际源码、迁移脚本和完整提交包，并提供单文件修复包。将此错误明确记录为本次迁移遗漏，不把修复后的链接或QEMU结果提前写为通过。

实际处理：已将Lab5最终entry.S迁入Lab6，核对导出标签、倒序复制边界、sp切换与__trapret目标均存在，生成补丁包。用户随后回传GNU链接和镜像生成成功截图，并通过课程评分60/60。


## 八 虚拟机评分回传记录

用户于2026年12月3日回传编译成功、Stride启动和make grade截图。评分为RR Scheduler 10/10、Stride Scheduler 10/10、priority behavior 30/30、check output 10/10，总分60/60，日志保留于/tmp/lab6_grade。

据此将三张真实截图收入images，更新report.md和运行说明。确认范围为真实GNU构建、QEMU启动、原配调度器断言、priority运行及回收检查。没有将评分截图解释为已测得1至5的CPU比例；原配priority的实际acc已在后续日志中补充；RR运行现象尚待回传。没有额外的Lab6 GDB实测，也没有代用户执行Git提交。


## 九 原配priority计数回传

用户回传五个子进程acc为392000、608000、804000、1008000、1208000，对应权重1至5，结束时约2010至2020ms。实际归一化比例1、1.55、2.05、2.57、3.08，随权重增加但没有精确按比例，报告如实分析有限观察窗口与启动阶段可能产生的影响，不把这些可能因素写成已确认根因。正常退出与内存检查均有原始日志证据。

后续按用户“只需要完成题目中的内容”的要求收束范围：交付必做三模块、原配priority运行与评分结果、报告问答、spec和prompt。Challenge未实现，额外测试程序不纳入交付。RR活动策略的QEMU运行现象仍使用原配程序补充。
