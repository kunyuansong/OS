# Lab5 用户程序

四个必做模块已实现，继承本组 Lab4 的 best-fit 物理页分配、Sv39 页映射、内核线程切换和循环调度。源文件保留 lab2/lab3/lab4/lab5 标记，Lab5 新增块按以下三个部分分别标注学号姓名，所有原lab5功能编号保留。扩展 COW 不在本次实现范围内。

## 三部分分工

| 部分 | 完成者 | 保留的原始注释 | 主要工作 |
| --- | --- | --- | --- |
| 第一部分 用户态系统调用 | 2411241 宋坤远 | `lab5 function1` | 系统调用分发、用户库ABI、异常入口与返回、时钟处理及控制台配套修正 |
| 第二部分 用户进程创建与装载 | 2410949 何翔 | `lab5 function2` | PCB扩充、首个用户进程、ELF装载、exec、用户栈及wait回收 |
| 第三部分 进程复制与进程控制 | 2413121 林科融 | `lab5 function3`、`lab5 function4` | fork与地址空间复制、页表回收、exit/yield/kill、调度衔接及资源统计 |

原文档模块三与模块四归入第三部分，因此代码中仍保留function3和function4，不为凑三部分删除功能标记。此次仅调整注释署名及文档分组，已通过130/130的程序逻辑保持一致。

## 在 Linux 虚拟机运行

在本目录执行：

```bash
make clean
make -j2
make qemu
```

默认使用 `riscv64-unknown-elf-` 工具链。若虚拟机使用 Linux GNU 工具链，所有 make 命令加 `GCCPREFIX=riscv64-linux-gnu-`。切换工具链后先 `make clean`。

QEMU 使用 virt、单核、128 MiB、默认 OpenSBI，以 `-kernel bin/ucore.img` 启动。默认用户程序为 `exit`。退出 QEMU：先按 Ctrl+A，再按 X。

单独运行其他程序：

```bash
make build-hello
make qemu
make build-spin
make qemu
make build-forktest
make qemu
```

最后一次 `build-*` 的选择会保留在已构建的内核中；要恢复默认 `exit`，执行 `make clean && make`。

普通启动应依次完成物理内存与 VMA 自检、打印 `kernel_execve`、执行用户程序，最后打印 `all user-mode processes have quit.` 和 `init check memory pass.`。用户回传的虚拟机截图已确认上述普通启动流程完成。Lab4 末尾的 `process exit!!` 占位 panic 已由完整退出流程替换。

无用户进程剩余时，init会显示一次`K>`并等待输入。已修复SBI无输入返回负值导致`K>`连续刷屏的问题。

## 原配评分

```bash
make grade
```

评分在 `/tmp/lab5_grade` 副本中注入原配 `tools/test_lab5.c`，测试内容和 `tools/grade.sh` 的断言保持不变。新增 `tools/grade.py` 只负责构建、QEMU 启停、超时和日志收集，从原 `grade.sh` 读取13组条件及7+3分配。用户回传的虚拟机评分结果为13项全部OK，实测总分130/130；截图见../report/images/03_grade.png。

无需 GDB 或 bc。成功或失败后都保留临时副本的 `.程序名.log` 和 `.程序名.build.log`，例如：

```bash
cat /tmp/lab5_grade/.exit.log
cat /tmp/lab5_grade/.spin.log
cat /tmp/lab5_grade/.forktest.log
```

再次 `make grade` 会重建该临时目录，请先备份要保留的日志。若需指定超时：`LAB5_TIMEOUT=120 make grade`。

## GDB

终端一：

```bash
make build-exit
make debug
```

终端二：

```bash
make gdb
# 若没有前缀 GDB：make gdb GDB=gdb-multiarch
```

内核和用户程序有两套符号。先停在最终切换用户态的位置，再加载用户 ELF：

```gdb
break kernel_execve_ret
continue
add-symbol-file obj/__user_exit.out
hbreak user/libs/syscall.c:15
continue
x/12i $pc
info registers pc a0 a1 a2 a3 a4 a5 sp sstatus sscratch
```

源码第15行有多个内联位置，GDB 可能创建多个断点位置。根据反汇编，用 `si` 到选定的 `ecall`，记录其实际地址。使用硬件断点可避免程序尚未映射时写入低地址断点失败。

在执行选定 `ecall` 前，可先记录 `$pc`，然后在内核 `exception_handler` 停下，观察 `tf->cause == 8` 和已保存的用户寄存器。返回侧使用：

```gdb
break lab5_sret if ($sstatus & 0x100) == 0
continue
info registers sstatus sepc sp sscratch
x/i $pc
si
info registers pc sp
```

`lab5_sret` 是实际 `sret` 指令的标签。先禁用前面多位置的用户断点及不用的内核断点，再跟踪返回侧。`exit` 不会返回原用户调用点，因此观察返回时选择 `getpid`、`putc` 或 `yield`，不要选择 `exit`。

完整双重 GDB 操作、QEMU源码分析、截图记录位置见 `../report/report.md`。普通QEMU运行和课程评分已由用户虚拟机完成；双重GDB仍待实测。
