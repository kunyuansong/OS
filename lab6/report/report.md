# Lab6 进程调度实验报告

本实验在本组Lab5已完成的用户进程、系统调用和内存管理基础上，将固定的进程总表扫描改为调度类框架，分别实现Round Robin和Stride。RR按队列顺序轮转，Stride按权重分配调度机会。两者共用进程唤醒、时钟节拍与上下文切换路径，默认运行Stride和priority程序。用户虚拟机已确认GNU编译、内核镜像生成和QEMU启动；课程评分四项全部通过，实测60/60。

## 一 分工与完成范围

| 部分 | 完成者 | 代码标记与内容 |
| --- | --- | --- |
| 第一部分 调度框架 | 2411241 宋坤远 | lab6 function1、function1-1、function1-2；PCB、时钟、运行队列衔接及新增系统调用 |
| 第二部分 RR | 2410949 何翔 | lab6 function2；链表轮转与时间片管理 |
| 第三部分 Stride | 2413121 林科融 | lab6 function3；斜堆、权重与模运算比较 |

保留lab2、lab3、lab4、lab5历史标记和署名，Lab6原始功能编号不改。必做三模块均已实现。Challenge 1的FIFO/SJF等扩展、Challenge 2的CFS未实现。

## 二 实验整体逻辑

先从Lab5迁入已完成的best-fit物理页管理、Sv39页表、用户映像装载、fork、wait、exit、异常返回与内核上下文切换，再接入Lab6预留的PCB调度字段和run_queue。迁移按文件和接口核对，保留Lab6新增的priority、matrix、调度头文件与用户接口，没有用旧工程整体覆盖新工程。

随后让内核在proc_init之前执行sched_init，确保第一次wakeup_proc时队列已存在。时钟中断每次递增ticks并调用调度类proc_tick，时间片耗尽只设置need_resched。用户trap返回前检查这个标记，必要时执行schedule；内核执行流仍通过wait、exit或显式schedule主动让出CPU。

最后实现两套策略。RR以循环链表维护就绪顺序；Stride以斜堆维护最小累计stride。schedule只负责入队、选择、出队和proc_run，不知道具体的数据结构。通过相同priority程序比较策略，才能把“程序能运行”与“份额符合权重”分开验证。

## 三 调度器框架与第一部分

### 3.1 PCB初始化与时钟

alloc_proc保留Lab5的零初始化、PROC_UNINIT、pid=-1和内核页表初始化，并显式设置rq=NULL、run_link自环、time_slice=0、斜堆节点三个指针为空、stride=0、priority=1。新进程尚未入队，rq为空用于检测重复入队；初始化节点不能代替实际发布进程。

IRQ_S_TIMER分支依次设置下一次时钟事件、递增ticks，并在current存在时调用sched_class_proc_tick(current)。不再沿用Lab5每100个tick直接设置调度标记的逻辑，否则Lab6的五tick时间片不会按预期消耗。软件中断清除与其他异常诊断继续保留。

内核时钟间隔为100000个计数，在本工程QEMU virt的10MHz时间基准下约为10ms；MAX_TIME_SLICE=5对应约50ms。sys_gettime返回ticks乘10毫秒，优先级调用255转到lab6_set_priority，用户侧沿用Lab5已修正的RV64 a0至a5固定寄存器ABI。

### 3.2 sched_class函数指针

| 成员 | 职责 | 调用时机 |
| --- | --- | --- |
| name | 调度类名称 | 初始化输出与识别策略 |
| init | 初始化运行队列 | sched_init选择策略后 |
| enqueue | 加入可运行进程并维护时间片和计数 | 唤醒非当前进程，或schedule重新加入当前可运行进程 |
| dequeue | 移除已选择进程 | pick_next之后，proc_run之前 |
| pick_next | 返回下一候选，空队列返回NULL | schedule中 |
| proc_tick | 消耗时间片并提出调度请求 | 每次时钟中断，通过统一包装调用 |

函数指针把稳定流程与可替换策略分开。框架持有sched_class，算法实现这些接口即可接入，不必为每种算法复制wakeup_proc和schedule，也不用在时钟中断里判断RR还是Stride。这类似C语言中的策略对象，但仍依赖清楚的接口前后置条件。

### 3.3 Lab5与Lab6队列比较

本组实际Lab5源码没有struct run_queue，schedule从全局proc_list出发扫描PROC_RUNNABLE进程。proc_list还包含睡眠和僵尸进程，是进程管理总表，不是专门的就绪队列。因此不能把文档的比较题理解为两个版本都已定义同名结构体。

Lab6引入run_queue：run_list供RR使用，lab6_run_pool供Stride使用，proc_num记录候选数量，max_time_slice记录单次连续运行上限。每个PCB另有run_link和斜堆节点，避免复用进程总表的list_link。一套结构同时预留两种容器，策略只使用自己的容器；切换策略时重新初始化，不能在运行中直接把链表内容当成斜堆。

### 3.4 框架函数变化

sched_init将rq绑定到全局__rq，设置最大时间片，再调用所选类init。默认指向stride_sched_class；定义SCHED_RR时指向default_sched_class。两个实现都链接进内核，初始化时选择其中一个作为活动策略。

wakeup_proc在关中断区域将非就绪进程改为PROC_RUNNABLE，清除wait_state；若它不是current，则加入活动运行队列。重复唤醒已就绪进程只警告，不再次插入。当前进程睡眠条件已解除但尚未真正切出时，无须提前入队。

schedule关中断后清除current->need_resched。如果当前仍是PROC_RUNNABLE且不是idle，则重新入队；随后pick_next，若有候选则dequeue，否则选idle。更新runs后，仅在next不同于current时调用proc_run。运行中的进程不保留在候选队列里；rq=NULL因而既可能表示正在运行，也可能表示未就绪，应同时查看state与current。

这一变化是Lab5到Lab6必须修改的函数对比。若只添加RR和Stride文件而保留Lab5扫描逻辑，调度类完全不参与选择，priority不会产生Stride应有的份额，队列记录也会失去一致性。

### 3.5 启动与调度流程

启动顺序为kern_entry → kern_init → dtb_init和pmm_init → 中断入口与vmm_init → sched_init → proc_init创建idle/init → clock_init及开中断 → cpu_idle。首次唤醒init时，活动队列已初始化。

```mermaid
flowchart TD
    A[用户程序运行] --> B[时钟中断进入trap]
    B --> C[设置下一事件并递增ticks]
    C --> D[sched_class_proc_tick current]
    D --> E[活动类proc_tick消耗time_slice]
    E --> F{时间片耗尽}
    F -- 是 --> G[need_resched置1]
    F -- 否 --> H[trap返回检查]
    G --> H
    H --> I{用户返回且need_resched}
    I -- 否 --> A
    I -- 是 --> J[schedule关中断并清标记]
    J --> K{当前仍可运行且非idle}
    K -- 是 --> L[enqueue当前进程]
    K -- 否 --> M[pick_next]
    L --> M
    M --> N{存在候选}
    N -- 是 --> O[dequeue候选]
    N -- 否 --> P[选择idle]
    O --> Q[必要时proc_run和switch_to]
    P --> Q
    Q --> R[恢复该进程的执行流]
    R --> A
```

主动wait/exit直接进入schedule；yield设置标记后由用户trap尾部进入同一流程。need_resched是延迟调度请求，不等于已经完成切换；内核态trap返回不随意抢占仍在执行的内核临界逻辑。idle的tick包装只设置标记，不把idle交给普通调度类或加入队列。

### 3.6 如何添加或切换算法

新增算法文件实现五个接口、导出sched_class对象，在头文件声明，并在sched_init选择它即可；Makefile已扫描kern/schedule中的C文件。若算法需要额外状态，再扩充PCB或run_queue并初始化。通用异常与进程切换路径无须为算法分别改写。

本次提供make SCHED=rr与make SCHED=stride，后者为默认。切换前执行make clean，防止复用另一策略的对象文件。该方式是编译期选择，不是运行时热切换。

## 四 Round Robin与第二部分

RR_init创建空链表，清零proc_num与堆指针；若传入最大时间片不合法则使用MAX_TIME_SLICE，也满足原配测试先清零mock队列再初始化的条件。

RR_enqueue先断言rq为空、run_link自环且不是idle，再用list_add_before把进程插到队尾。time_slice不大于0或超过上限时重置为上限，正常剩余片保留。这样主动yield不会自动获得全新时间片。随后同步rq与proc_num。

RR_dequeue确认所属队列与计数有效，list_del_init既摘链又恢复自环，再清rq并减计数。RR_pick_next空队列返回NULL，否则取run_list后第一个节点，通过le2proc恢复PCB地址；它不自行摘链，框架负责dequeue。

RR_proc_tick先把正数剩余时间片减一，再在小于等于0时置need_resched。处理无效负数时不继续递减。接口依赖框架关中断修改队列；断言用于暴露重复入队、错误出队等程序错误，不静默覆盖损坏状态。

RR优点是简单、同类CPU密集任务有较均等的机会，且不会因固定权重低而长期没有运行机会。缺点是不区分任务重要性和交互需求，调度公平也不等于响应时间公平。时间片太大，交互等待增加并趋近顺序执行；太小则切换、TLB及缓存干扰开销增加。若有n个持续就绪任务，忽略其他开销时，一轮等待大致随(n-1)倍时间片增长。

若要支持优先级RR，应在提示词明确选择“按优先级分层的轮转队列”还是“按权重设置不同时间片”，规定优先级范围、零值、动态修改、饥饿防护和相同优先级的FIFO规则，并给出两类负载的可测份额或延迟条件。仅增加priority字段不构成优先级调度。

当前实现是单核，关中断只保护本CPU。多核版本需要每CPU运行队列与锁、当前任务归属、迁移时锁序、负载均衡、远程唤醒/IPI、idle唤醒和并发资源生命周期约束；还要重新处理页表及TLB一致性，不能简单将QEMU的smp参数改大。

## 五 Stride与第三部分

### 5.1 调度规则和斜堆

每个进程保存累计stride，权重为lab6_priority。每次选择最小stride者，将其stride增加floor(BIG_STRIDE/priority)。权重越大，步长越小，达到其他任务累计值前能获得更多调度机会。

stride_init初始化空堆、空链表及计数。enqueue通过skew_heap_insert加入PCB内嵌节点，设置rq并增计数；dequeue通过skew_heap_remove删除指定节点，重置节点指针与rq并减计数。堆根的parent保持NULL，不能把已经脱离的旧父指针留给下一次删除。

pick_next取得最小者后需要更新其键。若只在堆根原地增加stride，直到框架出队前堆序会暂时失效。本实现先移出根、增加stride，再插回，并返回这个被选中的进程；框架随后从可能已变化的位置移除它。这样同一接口连续调用或检查堆序也保持有效。proc_num只在正式enqueue/dequeue时变化，pick内部重排不改变成员数量。代价是pick也具有斜堆插删的摊还开销，而不是只读根的O(1)；斜堆操作通常摊还O(log n)，单次最坏情形可能更高。

新建或睡眠唤醒的非当前任务入队时，将stride对齐到当前活动虚拟时间下界：在堆根和仍可运行的非idle当前进程中选较小者。当前运行者正常重新入队时保留累计值。此策略避免新进程固定从0开始、旧睡眠者携带久远计数回来，破坏模比较所需的跨度限制；也避免长时间睡眠后获得无限补偿。原配独立mock测试中current=NULL，保留测试显式设置的初始值。

### 5.2 零优先级和32位回绕

采用BIG_STRIDE=0x7fffffff，即2^31-1。setter把0改为1，把超过BIG_STRIDE的权重限制为BIG_STRIDE；pick侧再次防御性规范化，因此步长至少1，不出现除0或步长0造成长期独占。

比较器计算uint32_t delta=a.stride-b.stride。delta为0返回0，最高位为1返回-1，否则返回1。先做无符号减法，利用模2^32回绕，再解释相对先后，避免有符号减法本身溢出。返回值限定为-1、0、1，因为原斜堆代码检查的是comp(a,b)==-1，不能直接返回任意负差。

这种比较不是任意32位值的全序。前提是所有活动累计值的理论差严格小于2^31。对于初值相同、步长最大为PASS_MAX的固定就绪集合：若本轮最小为m，其余位于[m,m+PASS_MAX]，只增加该最小值且增量不超过PASS_MAX，更新后所有值仍落在这个长度至多PASS_MAX的区间；由归纳可保持该界。动态加入和唤醒时按上述下界对齐，延续活动集合的跨度约束。任意外部直接改写stride、跨队列迁移或违反该约束的mock数据仍可能破坏比较正确性。

例如a=0xfffffff0，b=0x20。b-a模2^32为0x30，所以b在a之后，不能按原始无符号数值把0x20看成最小。选择BIG_STRIDE小于2^31，且最小权重为1，可以避免差恰好为半个模空间时方向不唯一。若另行强制priority>1，也应按最大实际步长验证这个严格界，不能只凭常量名字判断。

### 5.3 为什么份额与权重成正比

对持续就绪且充分使用等长时间片的任务i，设步长di=floor(BIG_STRIDE/wi)，获得ni次调度后累计值约为初值+ni×di。每次选最小值，会使各累计值之差保持有界。因此当调度次数足够多时，ni×di近似相同，ni/nj约等于dj/di，进而约等于wi/wj。

整数除法有量化误差，有限窗口有启动顺序和收尾误差；特别大的权重使整数步长变粗，不能宣称对全部32位权重精确按比例。本实验1至5的权重相对BIG_STRIDE很小，量化误差很小。主动提前yield的任务仍按一次调度收费，频繁阻塞任务不满足连续满片假设，所以调度次数比例不能无条件等同实际CPU时间比例。

## 六 Spec与完整提示词

每个模块的完整提示词见prompt.md，统一使用RELY、GUARANTEE与SPECIFICATION。第一部分的spec描述初始化、时钟接入和队列状态迁移；第二部分规定空队列、队尾插入、时间片恢复与节点一致性；第三部分规定权重、模比较前提、堆键更新和比例条件。边界条件写成可检查的后置状态，而不是仅要求“实现正确算法”。

## 七 实际检查中发现的问题与处理

| 实际源码或检查情景 | 原因与处理 |
| --- | --- |
| Lab5固定每100tick置调度标记 | 改为每个tick调用活动类proc_tick，使Lab6时间片生效 |
| Lab5扫描proc_list，未消费Lab6运行队列 | 改为enqueue、pick_next、dequeue闭环，idle不入队 |
| 首次语法检查47个C文件有1个失败，trap.c缺current与do_exit声明 | Lab5曾间接依赖sched.h包含proc.h，Lab6头文件改为前置声明；显式include proc.h后47/47通过 |
| 原骨架用户调用按内存lw装参数，且无条件取五个变参 | 迁入Lab5固定RV64寄存器参数实现，再补时间和优先级封装，避免指针截断及越界读变参 |
| 选择后原地增加堆根stride会暂时破坏堆序 | pick中移除、更新、重新插入，然后由框架出队 |
| 零权重除0、超大权重步长0及直接无符号比较回绕 | 权重规范化、BIG_STRIDE严格小于2^31、无符号差最高位比较 |
| 新建或长期睡眠任务从陈旧stride重新参加比较 | 对齐活动虚拟时间下界；正常轮转保留累计值 |
| Makefile通过DEFS设置RR标记，会被build-*的命令行DEFS覆盖 | 将算法标记放入独立SCHED_CFLAGS，核对递归构建仍含-DSCHED_RR |
| 原评分脚本依赖异步QEMU、GDB停点及bc | 沿用Lab5有界Python驱动；读取原Lab6四组条件与10+10+30+10分值，保留日志与失败退出码 |
| 用户虚拟机GNU链接报undefined reference to kernel_execve_ret | 前序迁移漏掉kern/process/entry.S中的不返回汇编入口；现已迁入Lab5最终实现，从高地址向低地址复制36个RV64机器字，再将sp移到最终帧并跳转__trapret。C语法检查无法发现此类链接缺失；用户随后重新链接、生成镜像并通过QEMU课程评分 |
| 本机尝试用实际头文件执行宿主测试，RISC-V原子汇编约束不兼容Mac | 宿主测试跳过未使用的memlayout头内容，只检查调度算法、原PCB与容器；不把它当成RISC-V运行 |

以上记录区分本机检查与用户虚拟机反馈。make预演确认算法宏时曾报告本机缺少riscv64-unknown-elf-gcc；随后用户回传的真实截图补充确认了GNU链接、镜像生成和QEMU评分通过。

## 八 验证结果与虚拟机观察计划

### 8.1 已完成检查

| 检查 | 结果与边界 |
| --- | --- |
| 原工程47个C文件RV64语法 | 47/47通过；抑制原测试故意空指针/越界和旧宏相关诊断，不修改原测试 |
| 原注入器加入评分测试后的C语法 | 48/48通过 |
| 原配RR和Stride断言在宿主侧执行 | 两项PASS；实际调度器C源码与原test_lab6.c参与，宿主提供输出和panic适配 |
| 15万次Stride选择，初值靠近32位回绕点 | 权重1至5计数为10000、20000、30000、40000、50000；持续检查堆序与父指针 |
| 其他宿主边界检查 | RR队尾顺序、空堆、零权重、超大权重、唤醒基准对齐通过 |
| 评分驱动解析 | 识别原始四组条件，总分60，识别priority程序及禁止user panic的条件 |
| GNU汇编与完整链接 | 用户虚拟机成功链接bin/kernel并生成bin/ucore.img |
| QEMU启动 | 实测启用stride_scheduler并运行priority，完成fork和权重设置 |
| make grade | 用户回传四项全部OK，Total Score: 60/60 |
| priority原配短测 | 用户回传acc归一化为1、1.55、2.05、2.57、3.08；份额随权重增加，但没有接近1至5的理论比例 |
| RR的QEMU运行现象 | 原配RR接口断言已通过；活动策略切换为RR后的运行现象待补充 |

宿主输出如下，仅证明调度器逻辑，不是make grade输出：

```text
[Test RR Scheduler] PASS
[Test Stride Scheduler] PASS
Host Stride dispatch counts: 10000 20000 30000 40000 50000
Host queue/heap/wrap/weight/wakeup/RR checks passed
```

不能将Lab5的130/130沿用为Lab6成绩。Lab6原grade.sh只包含RR接口10分、Stride接口10分、priority行为30分、公共启动检查10分，总分60。它没有定量检查acc比例，所以应另外观察同负载下的实际分配。

### 8.2 虚拟机命令

```bash
cd lab6/code
make clean
make -j2
make qemu
# Ctrl+A，再X退出
make grade
```

RR运行观察：

```bash
make clean
make -j2 SCHED=rr
make qemu SCHED=rr
```

若使用riscv64-linux-gnu工具链，每条make追加GCCPREFIX=riscv64-linux-gnu-。异常时先保留首个编译错误或完整trapframe；评分日志在/tmp/lab6_grade/.priority.log及.priority.build.log，下次grade前备份。

### 8.3 虚拟机实测记录

虚拟机目录为~/riscv-lab/lab6/code。编译工具链前缀riscv64-unknown-elf-，成功链接bin/kernel，并由objcopy生成bin/ucore.img。testbss.c的原配越界测试产生编译警告，没有中止构建。截图没有提供GCC、QEMU精确版本，不作推定。

![GNU链接及内核镜像生成成功](images/01_build.png)

QEMU截图显示物理页、页表、SLOB和VMA自检通过，活动类为stride_scheduler，定时器已设置，pid=2运行priority，完成fork并设置五个子进程权重。截图底部输出不完整，不能据此转录各子进程acc数值。

![Stride启动并执行priority](images/02_stride_start.png)

退出QEMU，运行make grade，原注入器输出lab6 injection complete。四项结果如下：

```text
RR Scheduler           OK  10/10
Stride Scheduler       OK  10/10
priority behavior      OK  30/30
check output           OK  10/10
Total Score: 60/60
Logs retained at /tmp/lab6_grade
```

![Lab6课程评分全部通过60分](images/03_grade.png)

评分正常返回shell。按当前驱动与原始条件，priority行为项覆盖程序启动、权重设置、用户进程全部退出、init check memory pass以及禁止用户panic；公共项覆盖启动自检。因此可确认课程要求的运行与回收检查通过。RR和Stride的两项分数来自原配接口断言；它们不等同于分别在两种活动策略下完成了CPU份额对照。

完整priority日志确认all user-mode processes have quit和init check memory pass，核心输出按原样摘录于logs/priority_stride_excerpt.txt。实际数据及分析见下一节。原日志保留在虚拟机/tmp/lab6_grade/.priority.log，构建日志为.priority.build.log。再次make grade会重建临时目录，应先备份。

预期观察是：RR下五个CPU密集子任务获得接近的运行机会；Stride下权重1至5的acc大致随权重增长。priority.c使用累计次数作为CPU工作量代理，启动时刻、终端输出、调试停顿及退出窗口会造成偏差。它判断的是从系统启动计算的毫秒数超过2000，并非为每个子进程单独计满2秒。应同时检查原始acc，不只看最后取整后的sched result。

### 8.4 原配priority实测份额分析

用户回传日志中各子进程的数据如下。权重按priority.c中fork循环与PID对应，不把父进程权重6当作子进程权重。

| PID | 权重 | acc | 子进程结束时毫秒 | acc除以权重1进程 |
| --- | --- | --- | --- | --- |
| 3 | 1 | 392000 | 2010 | 1.000 |
| 4 | 2 | 608000 | 2020 | 1.551 |
| 5 | 3 | 804000 | 2010 | 2.051 |
| 6 | 4 | 1008000 | 2010 | 2.571 |
| 7 | 5 | 1208000 | 2010 | 3.082 |

本次计数随权重增加，但归一化比例约1∶1.55∶2.05∶2.57∶3.08，与1∶2∶3∶4∶5仍有明显偏差。最后sched result为1 2 2 3 3，是程序对原始比值取整的结果，不能写为精确比例验证通过。此前宿主侧15万次选择验证的是派发逻辑；这次测量包含真实启动、时钟与用户执行，是不同层次的证据。

原程序以系统启动后的2000ms为截止，每片约50ms，观察期只有约40个时间片。子进程在首次被选中后才调用setpriority，首次收费仍可能使用默认权重1；启动和初始累计值也有有限窗口效应。这些因素可能造成偏差，但当前数据不能单独确认偏差来源，不能据此排除实现问题。

本次报告保留原配程序的真实计数、权重与误差分析。RR的QEMU观察使用相同的原配priority程序；其预期为轮转执行，各子进程获得接近的机会，不按权重分配份额。当前没有该运行的回传结果，不将源码预期写成实测。题目要求的RR优缺点、时间片影响、优先级扩展与多核思考已在第四节回答。

## 九 与操作系统原理的联系

| 实验内容 | 原理知识 | 联系与差异 |
| --- | --- | --- |
| sched_class函数表 | 策略与机制分离 | 实验通过五个函数指针隔离算法；实际系统还涉及迁移、负载均衡和调度域 |
| run_queue与进程状态 | 就绪队列和生命周期 | 总进程表包含全部状态，候选队列只含等待CPU的可运行者；正在运行者在实验中已出队 |
| 时间片与时钟 | 抢占式调度和响应时间 | 硬件中断提供控制权，内核设置请求并在合适边界切换；本实验内核不任意抢占 |
| trapframe与context | 中断现场和线程上下文 | 前者保存用户异常现场，后者保存跨C调用的内核执行流，调度并不直接把用户寄存器当context切换 |
| RR | 公平轮转 | 面向等机会，不表达任务权重、截止期或服务质量 |
| Stride | 比例份额与虚拟时间 | 小步长代表更高权重，通过累计进度选择而非直接比较静态优先级 |
| 关中断维护队列 | 临界区与原子状态转换 | 足以服务当前单核；不能据此推导多核互斥成立 |
| wait/exit唤醒 | 阻塞同步和资源回收 | 事件满足后进入候选队列，不等于立即运行；退出者先离开可运行状态再调度 |

## 十 重要但未覆盖的原理

本次未覆盖多核调度域与任务迁移、内核完全抢占、实时截止期调度、优先级继承与反转治理、cgroup层次份额、能耗和异构CPU感知、NUMA亲和性、完整I/O睡眠补偿，以及基于实际CPU运行时间的精确虚拟时间记账。Stride按派发次数收费，不能直接等同生产系统中的按实际执行时间计费。CFS仅为选做阅读方向，没有在本次代码中实现或验证。

