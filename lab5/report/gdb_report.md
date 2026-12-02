# Lab5 系统调用及返回的双重 GDB 调试报告

实验成员：2411241 宋坤远、2410949 何翔、2413121 林科融  
实验内容：Lab5 分支任务 GDB 调试系统调用以及返回  
记录日期：2026年12月2日

## 一 实验目的与结论

本实验使用两个GDB分别调试ucore和运行ucore的QEMU，观察用户程序执行ECALL后进入内核、系统调用处理完成后通过SRET返回用户态的过程，并阅读相关QEMU源码，理解TCG指令翻译与运行期CPU状态更新的关系。

本次选择hello程序的字符输出调用作为观测对象。用户程序在0x8000aa执行ECALL，调用号a0为30，参数a1为72，即字符H。实验先在ucore层验证异常帧与返回现场，再使用带调试信息的QEMU重复该调用，最终在同一用户返回断点处核对两层状态。最终结果为Guest PC=0x8000ae、SP=0x7ffffef0、a0=0，同时Host读取的来宾priv=0、PC=0x8000ae，确认完成U态到S态再回到U态的完整往返。

TCG部分通过GDB阅读了trans_ecall和trans_sret的实际源码；运行期断点命中了riscv_raise_exception、riscv_cpu_do_interrupt及helper_sret。本报告据此分别记录源码阅读和运行期实测，不将查看翻译函数源码写成已命中翻译函数执行断点。

## 二 调试环境与两个 GDB 的分工

### 2.1 环境记录

| 项目 | 本次环境 |
| --- | --- |
| Linux虚拟机用户 | sky |
| 虚拟机中QEMU进程的宿主架构 | ARM aarch64 |
| ucore来宾架构 | RISC-V RV64，Sv39分页 |
| 实验工程目录 | /home/sky/riscv-lab/lab5/code |
| 用户程序 | hello |
| 内核符号文件 | bin/kernel |
| 用户程序符号文件 | obj/__user_hello.out |
| Guest GDB | gdb-multiarch，连接localhost:1234 |
| Host GDB | sudo启动的gdb-multiarch，附加QEMU进程 |
| QEMU机器配置 | virt，单核，128 MiB，默认OpenSBI |
| 实际调试用QEMU | /home/sky/riscv-lab/qemu-6.2.0/build-debug/qemu-system-riscv64 |
| 调试用QEMU文件信息 | with debug_info，not stripped |

最初查询系统/usr/bin/qemu-system-riscv64，版本输出为6.2.0（Debian 1:6.2+dfsg-2ubuntu6.31），文件已剥离符号。随后找到既有build-debug可执行文件，重新用该版本启动内核，再附加Host GDB。系统安装版的完整版本字符串只描述系统二进制，不作为本地build-debug构建的补丁版本或提交号。

回传记录未包含GCC、GDB的精确版本和本地QEMU源码提交号，因此不作推定。Host附加时的QEMU进程号为33302；该PID只对应当次运行，重新启动后需要重新查询。

![图1 找到带调试信息的QEMU及系统版本输出](images/gdb/01_qemu_environment.png)

### 2.2 三个终端与两层状态

| 终端 | 作用 | 主要观察对象 |
| --- | --- | --- |
| 终端A | 运行QEMU，显示ucore串口输出 | hello输出和内核启动信息 |
| 终端B Guest GDB | 通过QEMU的GDB接口调试ucore及用户程序 | Guest指令、trapframe、寄存器与内核函数 |
| 终端C Host GDB | 调试Linux中的QEMU进程 | QEMU的C函数、CPURISCVState与TCG源码 |

终端B使用的$pc表示来宾指令地址。终端C使用的$pc表示当前宿主线程的执行地址，而env->pc表示QEMU保存的来宾PC。两层GDB都显示(gdb)提示符，但符号表、地址空间和寄存器含义不同。终端C附加ARM aarch64的QEMU时由GDB识别目标架构，不沿用终端B的RISC-V架构设置。

当Host断点暂停QEMU时，Guest GDB可能显示Continuing并等待远程响应。此时先操作Host，恢复QEMU后Guest才有机会命中自己的断点。

## 三 调试思路与完整调用链

本次沿一条能够正常返回的字符输出系统调用进行观察。hello的cprintf通过用户库sys_putc发起请求；选择该调用是因为输出一个字符后会返回，便于检查ECALL前后的PC、SP和返回值。exit成功后不会返回原调用点，不适合承担返回现场的验证。

```text
hello 用户程序
  → 用户库 sys_putc，把30和字符参数放入a0、a1
  → ECALL，触发用户态环境调用异常
  → QEMU生成并分发异常，保存异常CSR并进入S态
  → ucore的__alltraps保存现场并切换到内核栈
  → trap → exception_handler → syscall → sys_putc
  → 内核输出字符H，把返回值写入用户a0
  → RESTORE_ALL恢复寄存器，执行SRET
  → QEMU的helper_sret处理模式和状态恢复
  → 用户程序在ECALL后一条指令继续
```

硬件陷入动作由QEMU模拟，例如更新sepc、scause、stvec相关执行位置和特权级；完整通用寄存器现场及用户栈与内核栈的转换由ucore异常入口和返回汇编完成。

## 四 ucore 层的系统调用及返回

### 4.1 启动并加载内核符号

在实验目录选择hello后，先启动暂停状态的QEMU：

```bash
cd ~/riscv-lab/lab5/code
make build-hello
make debug
```

-S选项会让来宾CPU在启动时暂停，等待GDB，因此控制台暂时无新输出属于正常情况。在另一个终端连接：

```bash
cd ~/riscv-lab/lab5/code
make gdb GDB=gdb-multiarch
```

本环境没有riscv64-unknown-elf-gdb，实际通过GDB变量改用gdb-multiarch完成连接。以下GDB命令均在相应终端逐条输入并回车。

```gdb
set pagination off
tbreak kernel_execve_ret
continue
```

在kernel_execve_ret停止时，用户ELF已由load_icode装载，后续将经通用异常返回路径进入U态。

### 4.2 加载用户符号并定位 ECALL

默认make gdb只加载内核符号，需要另行加载hello的ELF：

```gdb
add-symbol-file obj/__user_hello.out
hbreak user/libs/syscall.c:15
continue
x/8i $pc
```

加载符号时确认提示输入y。用户syscall为内联函数，本次GDB报告三个断点位置。实际第一次命中sys_putc中的ECALL，得到：

| 观测项 | 实测值 | 解释 |
| --- | --- | --- |
| 当前指令 | ecall | 发起系统调用 |
| PC | 0x8000aa | 本次构建的ECALL地址 |
| a0 | 30，即0x1e | SYS_putc调用号 |
| a1 | 72，即0x48 | ASCII字符H |
| SP | 0x7ffffef0 | 用户栈指针 |

![图2 用户态ECALL及调用参数](images/gdb/02_guest_ecall.png)

ECALL地址及后续地址均由实际反汇编确认；其他构建重新定位，不直接照抄本报告的地址。为便于同一Guest GDB会话内比较，可保存：

```gdb
set $callpc = $pc
set $usersp = $sp
set $returnpc = $pc + 4
```

### 4.3 进入异常处理与准备返回

禁用已命中的用户断点，避免每输出一个字符都重复停住；再在exception_handler入口设置临时断点并继续。入口处实测trapframe.cause=0x8、epc=0x8000aa，表明捕获的是当前用户ECALL。

内核识别CAUSE_USER_ECALL后，将保存的epc增加4，再分发系统调用。ECALL固定占四字节，即使启用压缩指令，也不能在这里将步长写成2。系统调用结束后，在lab5_sret停住，观察到：

| 字段 | 实测值 |
| --- | --- |
| 当前指令 | sret |
| sepc | 0x8000ae |
| sp | 0x7ffffef0 |
| sscratch | 0xffffffffc04fb000 |
| sstatus & 0x100 | 0，即SPP=0 |

![图3 ECALL异常帧与SRET前的返回现场](images/gdb/03_guest_sret.png)

lab5_sret标记位于RESTORE_ALL之后，因此该处SP已恢复为用户SP；sscratch保存下次用户陷入时需要的内核栈顶。返回目标地址比ECALL地址大4，避免返回后重复执行同一条ECALL。

### 4.4 使用硬件断点确认实际返回

第一次对SRET执行si时，没有取得预期的返回后停点，hello继续执行到结束。本次没有独立定位该单步现象的根因，后续改用明确的返回地址断点进行验证。

在同一构建的重新运行中，使用thbreak *0x8000ae并continue，实际在用户返回地址停止，读到PC=0x8000ae、SP=0x7ffffef0、a0=0。这验证了返回位置、用户栈和系统调用返回值。随后双重GDB阶段又在该返回断点检查Host保存的来宾特权级，使返回结果得到两层状态的相互验证。

## 五 QEMU 层的 ECALL 处理

### 5.1 切换到带符号的 QEMU

确认build-debug可执行文件包含调试信息后，结束旧QEMU，用该版本重新启动：

```bash
make -C ~/riscv-lab/lab5/code debug QEMU=/home/sky/riscv-lab/qemu-6.2.0/build-debug/qemu-system-riscv64
```

Guest GDB重新连接并停在已确认的ECALL地址。此时尚未执行ECALL，再在第三个终端查询并附加实际QEMU进程：

```bash
ps -eo pid,args | grep '[q]emu-system-riscv64'
sudo gdb-multiarch -q -p 33302
```

33302是本次观测PID，复现时使用查询到的实际值。附加后Host最初停在系统库ppoll；缺少ppoll.c源码不妨碍QEMU自己的符号解析。本次info address helper_sret成功返回函数地址。

### 5.2 捕获 QEMU 生成的异常

Host设置条件断点，只观察用户模式的ECALL：

```gdb
break riscv_raise_exception if exception == 8 && env->priv == 0
continue
```

待Host显示Continuing后，在Guest设置lab5_sret临时断点，再continue。ECALL被执行后，Host在target/riscv/op_helper.c第30行命中riscv_raise_exception：

```text
exception = 8
env->priv = 0
env->pc = 0x8000aa
```

这说明QEMU正在以U态CPU状态处理当前ECALL。截图中函数第三个参数pc=0，不代表来宾PC为零。该参数用于QEMU内部退出与状态恢复路径，当前来宾指令地址应由env->pc读取。

保存CPU状态指针，再在异常分发函数停止：

```gdb
set $rv_env = env
p $rv_env->priv
p/x $rv_env->pc
tbreak riscv_cpu_do_interrupt
continue
p cs->exception_index
```

实际命中cpu_helper.c第968行，exception_index=8。

![图4 QEMU异常生成与异常分发断点](images/gdb/04_qemu_ecall.png)

### 5.3 观察 QEMU 模拟的硬件陷入

在Host执行finish，运行至riscv_cpu_do_interrupt返回，再通过保存的$rv_env读取状态：

| 字段 | 实测值 | 说明 |
| --- | --- | --- |
| priv | 1 | 来宾已进入S态 |
| sepc | 0x8000aa | 保存ECALL地址 |
| scause | 0x8 | 用户态ECALL异常 |
| pc | 0xffffffffc0200d50 | 内核异常入口 |
| stvec | 0xffffffffc0200d50 | 与本工程直接入口PC相同 |

![图5 QEMU完成陷入后的特权级及异常CSR](images/gdb/05_qemu_trap_state.png)

源码中，QEMU还按异常委派和当前模式维护中断使能等状态，将控制流送到正确入口。本次表中列出的字段是直接读取的实测数据；其余位更新逻辑来自源码阅读，不作为另行采集到的寄存器记录。

## 六 QEMU 层的 SRET 及返回验证

### 6.1 命中返回辅助函数

在Host禁用已完成观察的异常断点，设置helper_sret断点后继续。Guest命中lab5_sret，再在返回地址登记临时硬件断点并continue。

```gdb
thbreak *0x8000ae
continue
```

Host在target/riscv/op_helper.c第79行命中helper_sret，读取到：

```text
env->priv = 1
env->sepc = 0x8000ae
```

![图6 QEMU进入helper_sret时仍处于S态](images/gdb/06_qemu_sret_entry.png)

helper_sret源码会检查执行权限和返回地址，依据SPP取得目标模式，维护中断状态并调用模式切换函数，最后返回目标地址。返回地址被TCG生成的执行路径用于继续来宾执行。

### 6.2 处理 finish 停点与预期不一致的问题

本次在helper_sret中执行finish后，Host停在cpu_exec的sigsetjmp附近，而非预期的普通函数返回停点。当时读取priv仍为1，且没有取得预期的helper正常返回值。本报告保留这一实际观察，不将该中间读数改写为0，也不以理论上应返回0x8000ae替代实测输出。

随后让QEMU继续运行，直到Guest真正命中0x8000ae的临时硬件断点。在该明确的用户返回停点，再暂停Host核对保存的来宾CPU状态，避免把QEMU执行循环中的其他停点与SRET刚返回的状态混淆。

![图7 TCG的SRET源码及Guest返回断点 同时保留finish后的中间读数](images/gdb/08_tcg_sret_and_return.png)

### 6.3 最终结果

Guest在返回断点的读取结果：

```text
pc = 0x8000ae
sp = 0x7ffffef0
a0 = 0
```

保持Guest停住，在Host按Ctrl+C取得提示符，读取同一个CPU状态：

```gdb
p $rv_env->priv
p/x $rv_env->pc
```

实际结果为priv=0、pc=0x8000ae。

![图8 最终确认来宾已回到U态](images/gdb/09_final_user_mode.png)

至此，两层观测在相同返回断点闭合：来宾返回到ECALL后一条指令，用户栈保持为0x7ffffef0，字符输出返回0，QEMU保存的模式确实是U态。

## 七 TCG 指令翻译与源码分析

### 7.1 源码阅读记录

在Host GDB中执行：

```gdb
set pagination off
set listsize 25
list trans_ecall
list trans_sret
```

实际读取的文件为QEMU 6.2.0的target/riscv/insn_trans/trans_privileged.c.inc。这里的list仅显示源码，不会执行翻译函数，也不能视为已在该函数中命中运行断点。

![图9 GDB显示ECALL翻译函数源码](images/gdb/07_tcg_ecall.png)

### 7.2 ECALL 的翻译与运行期异常

trans_ecall第24行调用generate_exception，生成以RISCV_EXCP_U_ECALL表示的异常执行路径。该版本先统一使用U_ECALL编码，后续异常分发再依据实际特权级修正原因。因此不能把该翻译函数中的统一编码误解为所有ECALL都来自U态。

本次观测对象确实来自U态，已由运行时env->priv=0和exception=8验证。riscv_raise_exception设置待处理异常编号并退出当前执行路径，riscv_cpu_do_interrupt再完成异常CSR、模式和入口PC的更新。

### 7.3 SRET 的翻译与运行期辅助函数

trans_sret第77行生成记录来宾当前PC的操作，第80行通过gen_helper_sret生成helper调用，第81行通过tcg_gen_exit_tb生成退出当前翻译块的操作，第82行将块标记为不顺序继续。

翻译阶段的gen_helper_sret是在生成宿主代码；执行生成的代码时，才会调用helper_sret处理来宾的返回语义。本次在Host真实命中helper_sret，说明已经进入运行阶段。特权级变化会影响后续指令解释与执行，因此SRET翻译路径需要结束当前块，后续执行根据新的CPU状态继续。

### 7.4 对 TCG 的理解

TCG将Guest指令转换为中间表示，再生成宿主可执行指令，并把结果组织为Translation Block进行缓存。本环境的Guest指令为RISC-V，宿主执行架构为ARM aarch64；QEMU通过生成并执行宿主代码，维护来宾CPU的寄存器、特权级和异常状态。

翻译与执行是不同阶段。命中已缓存的TB时，不一定再次经过trans_ecall或trans_sret的C翻译函数；运行期helper仍可能被生成的代码调用。TCG翻译函数断点是否触发不能独自证明某条Guest指令是否执行，应结合Guest PC、运行期helper和模拟CPU状态判断。

### 7.5 与之前地址翻译实验的联系

之前的双重GDB地址翻译实验关注Guest虚拟地址如何经页表变为Guest物理地址，以及QEMU如何处理软件TLB未命中。相关访存指令同样先由TCG翻译，再执行生成的内存访问路径；必要时才进入地址翻译慢路径。

| 机制 | 处理的问题 | 典型结果 |
| --- | --- | --- |
| TCG指令翻译 | 如何用宿主指令执行Guest指令 | 可执行的宿主代码和TB |
| MMU地址翻译 | Guest虚拟地址对应哪个物理地址及权限 | 页表检查和地址转换结果 |
| TB缓存 | 哪段Guest代码已有匹配CPU状态的翻译结果 | 复用生成的宿主代码 |
| QEMU软件TLB | 某类访存能否复用已有地址转换 | 命中快速路径或进入慢路径 |

因此两次实验共同展示了软件模拟硬件的方式，但分别聚焦于地址转换和特权级转换。TCG翻译、页表遍历以及不同缓存机制需要分层理解。

## 八 调试中遇到的问题与 AI 协作

本次实际操作以命令执行后的终端输出作为依据。遇到问题时，先提供当前终端状态，再由AI结合工程代码和QEMU版本提出下一步检查，最后通过新输出确认结果。

| 实际现象 | 当时的问题与分析 | 采用处理及验证 |
| --- | --- | --- |
| make gdb报找不到riscv64-unknown-elf-gdb | 构建工具可用，但默认调试器命令不存在 | 改为GDB=gdb-multiarch，成功连接 |
| 一次粘贴多条GDB命令后提示on或off expected | 多行文本被作为同一命令解析 | 改为逐条输入并回车 |
| make debug后控制台没有新输出 | 来宾CPU因-S暂停，尚未continue | 连接Guest GDB后继续，命中预设断点 |
| 需要在用户库中下断点 | 内核和用户程序使用不同ELF符号表 | add-symbol-file加载hello，命中用户sys_putc |
| 系统QEMU文件显示stripped | 需要QEMU自身的调试信息 | 找到既有build-debug版本并重新启动，成功附加 |
| Host初次附加显示ppoll.c不存在 | 缺少系统库源码，不等于QEMU符号也不存在 | 查询helper_sret地址成功，继续QEMU源码调试 |
| 对SRET执行si后程序直接跑到结束 | 该次单步未取得预期停点，根因未单独确认 | 在反汇编确定的返回地址设硬件断点，捕获PC和SP |
| Host暂停时Guest显示Continuing | 两层GDB存在依赖，QEMU暂停时不能响应Guest继续执行 | 先恢复Host，再执行Guest需要远程响应的命令 |
| 源码显示停在分页提示 | 尚在显示源码，没有等待新的GDB命令 | 按q返回，设置pagination off |
| helper_sret中finish后priv仍为1 | 停点已到执行循环，不足以判定刚返回的模式 | Guest命中返回地址后再暂停Host，最终验证priv=0 |

调试中最有启发的一点是，单个看似异常的中间读数不能替代完整证据。priv=1曾与最初预期不符，但通过检查停点、保留Guest返回断点并重新读取CPU状态，最终确认返回过程正确。两层调试器要在明确的同一来宾执行位置比较状态，才能避免误判。

## 九 结论与原理对应

本次已观察到以下连续关系：用户程序在0x8000aa以U态执行ECALL；QEMU捕获异常8并将来宾切换为S态，将PC设置到stvec所指内核入口；ucore处理字符输出并将返回地址调整到0x8000ae；QEMU处理SRET后，Guest在该地址暂停，Host也确认来宾priv=0。

| 原理知识点 | 本次观察 |
| --- | --- |
| 系统调用ABI | a0=30标识字符输出，a1=72传递字符H，返回值经a0送回 |
| 特权级切换 | priv从0变1，最终在用户返回断点为0 |
| 异常上下文 | sepc保存ECALL地址，scause记录异常8，ucore保存通用寄存器现场 |
| 异常返回 | 返回目标为原PC加4，SP恢复，SPP=0，用户代码继续执行 |
| 模拟器执行机制 | TCG生成宿主代码，运行期helper维护来宾CPU状态 |
| 调试方法 | Guest指令断点与Host C函数断点相互校验 |

通过本实验，我们将“用户库封装—异常陷入—内核分发—异常返回”连成了可观测的链路。TCG源码阅读进一步说明，QEMU需要区分翻译阶段和执行阶段，再通过软件维护原本由硬件完成的状态转换。
